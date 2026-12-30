#!/usr/bin/env python3
"""Update the vendored SQLite and generate its Scheme bindings.

  sqlite/update.py              vendor the current release from sqlite.org, if it is newer
  sqlite/update.py --generate   rewrite src/sqlite_bindings.inc from vendor/sqlite3.h
  sqlite/update.py --check      test the generator and fail if the bindings are stale

New releases are merged without review, so the generator binds a function only when every
parameter and the result are covered by a rule known to be safe. Everything else is
skipped, and listed with the reason at the top of the generated file. To bind a skipped
function, read its documentation, then add it to one of the REVIEWED tables below or
write it by hand in src/sqlite_scheme.c.
"""

import argparse
import hashlib
import io
import re
import sys
import textwrap
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SOURCE = ROOT / "vendor/sqlite3.c"
HEADER = ROOT / "vendor/sqlite3.h"
BINDINGS = ROOT / "src/sqlite_bindings.inc"
SITE = "https://sqlite.org/"

# ── What a person has checked ─────────────────────────────────────────────────

# Written in src/sqlite_scheme.c.
HANDWRITTEN = {
    "sqlite3_backup_finish", "sqlite3_backup_init", "sqlite3_blob_close", "sqlite3_blob_read",
    "sqlite3_blob_write", "sqlite3_close", "sqlite3_close_v2", "sqlite3_column_blob",
    "sqlite3_column_text", "sqlite3_exec", "sqlite3_finalize", "sqlite3_open", "sqlite3_open_v2",
}  # fmt: skip

# Reviewed: the integer after the string is the string's length, so Scheme passes only the string.
STRING_WITH_LENGTH = {
    "sqlite3_keyword_check", "sqlite3_prepare", "sqlite3_prepare_v2", "sqlite3_prepare_v3",
}  # fmt: skip

# Reviewed: the integer after a string is something else.
INTEGER_NOT_LENGTH = {
    "sqlite3_blob_open", "sqlite3_strlike", "sqlite3_strnicmp", "sqlite3_wal_checkpoint_v2",
}  # fmt: skip

# Reviewed: (pointer, byte count, destructor) is one value, which SQLite can be told to copy.
COPIED_VALUE = {"sqlite3_bind_blob", "sqlite3_bind_blob64", "sqlite3_bind_text"}

# Reviewed: each T* is written once, and strings are NUL-terminated and stay SQLite's.
OUT_PARAMETERS = {
    "sqlite3_blob_open", "sqlite3_db_status", "sqlite3_db_status64", "sqlite3_prepare",
    "sqlite3_prepare_v2", "sqlite3_prepare_v3", "sqlite3_status", "sqlite3_status64",
    "sqlite3_table_column_metadata", "sqlite3_wal_checkpoint_v2",
}  # fmt: skip

# Reviewed: the caller frees the string with sqlite3_free.
OWNED_STRING = {"sqlite3_expanded_sql"}

# Reviewed: returns a connection the caller already has.
KNOWN_DATABASE = {"sqlite3_db_handle"}

# Reviewed: frees memory, but not a handle.
NOT_TEARDOWN = {"sqlite3_db_release_memory", "sqlite3_release_memory"}

TEARDOWN = re.compile(r"close|delete|destroy|_end$|final|finish|free|release|shutdown")

SKIP = [
    (r"sqlite3_\w*16(le|be)?(_v\d+)?", "UTF-16"),
    (r"sqlite3_win32_\w+", "Windows only"),
    (r"sqlite3_(shutdown|os_init|os_end)", "not safe while a connection is open"),
    (r"sqlite3_(vtab_\w+|declare_vtab|overload_function)", "only useful to a virtual table"),
    (r"sqlite3_(enable_)?load_extension", "left out of this build"),
    (r"sqlite3_(snapshot|stmt_scanstatus|preupdate)_?\w*", "left out of this build"),
    (r"sqlite3_keyword_name", "its string has no terminator"),
]

# "#ifndef X" for these is not a condition: the include guard, and an option this build does not set.
ALWAYS_ON = ("SQLITE3_H", "SQLITE_OMIT_COMPILEOPTION_DIAGS")

# ── Rules ─────────────────────────────────────────────────────────────────────

HANDLES = {
    "sqlite3*": "H_DB",
    "sqlite3_stmt*": "H_STMT",
    "sqlite3_blob*": "H_BLOB",
    "sqlite3_backup*": "H_BACKUP",
}
SCALARS = {
    "int": "arg_int",
    "unsigned int": "arg_uint",
    "sqlite3_int64": "arg_int64",
    "sqlite3_uint64": "arg_uint64",
    "double": "arg_double",
}
INTEGER_TYPES = {"int", "unsigned int", "sqlite3_int64", "sqlite3_uint64"}
STRING_RESULTS = {"const char*", "sqlite3_filename"}
DESTRUCTOR = "void(*)(void*)"


class Skip(Exception):
    """A function no rule covers. The message says why."""


def split_header(header):
    """Drops comments, and separates what is always declared from what is under an #if."""
    header = re.sub(r"/\*.*?\*/", " ", header, flags=re.S).replace("\\\n", " ")
    always, conditional, blocks = [], [], []
    for line in header.splitlines():
        if re.match(r"\s*#\s*if", line):
            blocks.append(not re.match(rf"\s*#\s*ifndef\s+({'|'.join(ALWAYS_ON)})\s*$", line))
        elif re.match(r"\s*#\s*endif", line):
            blocks.pop()
        else:
            (conditional if any(blocks) else always).append(line)
    return "\n".join(always), "\n".join(conditional)


def split_parameters(text):
    parts, depth, start = [], 0, 0
    for i, ch in enumerate(text):
        depth += (ch == "(") - (ch == ")")
        if ch == "," and depth == 0:
            parts.append(text[start:i])
            start = i + 1
    parts.append(text[start:])
    return [p.strip() for p in parts]


def type_of(parameter):
    """'const char *zSql' -> 'const char*'. Anything unusual comes back as something no rule matches."""
    if "(" in parameter:
        return re.sub(r"\s", "", re.sub(r"\bx[A-Z]\w*", "", parameter)).replace("void(*)(void*)", DESTRUCTOR)
    tokens = re.findall(r"\w+|\.{3}|\S", parameter)
    keywords = {"char", "const", "double", "int", "long", "unsigned", "void"}
    if len(tokens) > 1 and re.fullmatch(r"[A-Za-z_]\w*", tokens[-1]) and tokens[-1] not in keywords:
        tokens.pop()
    name = " ".join(tokens).replace(" *", "*").replace("char const", "const char")
    return "unsigned int" if name == "unsigned" else name


def functions(text):
    """Yields (name, result type, parameter types, deprecated) for every prototype."""
    for declaration in re.findall(r"^\s*((?:SQLITE_API|SQLITE_DEPRECATED)\b[^;{]*);", text, flags=re.M):
        match = re.fullmatch(r"(.*?)\b(sqlite3_\w+)\s*\((.*)\)\s*", declaration, flags=re.S)
        if match:
            result, name, parameters = match.groups()
            deprecated = "SQLITE_DEPRECATED" in result
            result = re.sub(r"\bSQLITE_\w+\b", "", result)
            types = [type_of(p) for p in split_parameters(parameters)]
            yield name, type_of(result.strip() + " x"), [] if types == ["void"] else types, deprecated


def generate_function(name, result, parameters):
    """The C text of one binding, or raises Skip."""
    for pattern, reason in SKIP:
        if re.fullmatch(pattern, name):
            raise Skip(reason)
    if TEARDOWN.search(name) and name not in NOT_TEARDOWN:
        raise Skip("looks like it frees something")
    if "..." in parameters or "va_list" in parameters:
        raise Skip("variable arguments")
    if name not in COPIED_VALUE:
        if any("(" in kind for kind in parameters):
            raise Skip("takes a callback")
        if any(re.fullmatch(r"(const )?void\*", kind) for kind in parameters):
            raise Skip("takes a void pointer")

    arguments, passed, outs, scheme_index = [], [], [], 0
    i = 0
    while i < len(parameters):
        kind, following = parameters[i], parameters[i + 1 : i + 3]
        variable = f"a{scheme_index}"
        if name in COPIED_VALUE and kind in ("const char*", "const void*") and following[1:] == [DESTRUCTOR]:
            reader = "arg_text" if kind == "const char*" else "arg_bytes"
            arguments.append(f"const Span {variable} = {reader}(&c, {scheme_index});")
            passed += [f"{variable}.data", f"({following[0]}){variable}.length", "SQLITE_TRANSIENT"]
            i += 3
        elif kind == "const char*" and following[:1] and following[0] in INTEGER_TYPES:
            if name in STRING_WITH_LENGTH:
                arguments.append(f"const Span {variable} = arg_text(&c, {scheme_index});")
                passed += [f"{variable}.data", f"({following[0]}){variable}.length"]
                i += 2
            elif name in INTEGER_NOT_LENGTH:
                arguments.append(f"const char* const {variable} = arg_string(&c, {scheme_index});")
                passed.append(variable)
                i += 1
            else:
                raise Skip("may take a string length")
        elif kind == "const char*":
            arguments.append(f"const char* const {variable} = arg_string(&c, {scheme_index});")
            passed.append(variable)
            i += 1
        elif kind in SCALARS:
            arguments.append(f"const {kind} {variable} = {SCALARS[kind]}(&c, {scheme_index});")
            passed.append(variable)
            i += 1
        elif kind in HANDLES:
            arguments.append(f"{kind} const {variable} = arg_handle(&c, {scheme_index}, {HANDLES[kind]});")
            passed.append(variable)
            i += 1
        elif kind.endswith("*") and (kind[:-1] in INTEGER_TYPES | HANDLES.keys() | {"const char*"}):
            if name not in OUT_PARAMETERS:
                raise Skip("unreviewed pointer parameter")
            outs.append((f"o{len(outs)}", kind[:-1]))
            passed.append(f"&{outs[-1][0]}")
            scheme_index -= 1
            i += 1
        else:
            raise Skip(f"no rule for {kind}")
        scheme_index += 1

    call = f"{name}({', '.join(passed)})"
    locked = True
    if outs:
        if result != "int":
            raise Skip("out-parameters without a result code")
        pushes = []
        for variable, kind in outs:
            if kind in HANDLES:
                pushes.append(f"push_handle(&c, {HANDLES[kind]}, {variable});")
            else:
                pushes.append(f"{'push_string' if kind == 'const char*' else 'push_int'}(&c, {variable});")
        declarations = [f"{kind} {variable} = {'0' if kind in INTEGER_TYPES else 'nullptr'};" for variable, kind in outs]
        body = [*declarations, "call_lock(&c);", f"if (check(&c, {call})) {{", *(f"    {p}" for p in pushes), "}"]
    elif result in STRING_RESULTS:
        body = ["call_lock(&c);", f"push_string(&c, {call});"]
    elif result == "char*" and name in OWNED_STRING:
        body = [f"char* const text = {call};", "push_string(&c, text);", "sqlite3_free(text);"]
    elif result in HANDLES and name in KNOWN_DATABASE:
        body = [f"push_known_database(&c, {call});"]
    elif result in ("int", "unsigned int", "sqlite3_int64"):
        body = [f"push_int(&c, {call});"]
    elif result == "double":
        body = [f"push_double(&c, {call});"]
    elif result == "void":
        body = [f"{call};"]
    elif result in HANDLES or result == "char*":
        raise Skip("unreviewed ownership of the result")
    elif re.fullmatch(r"(const )?void\*", result):
        raise Skip("returns a void pointer")
    else:
        raise Skip(f"no rule for {result}")
    return "\n".join([
        f"NATIVE(scm_{name}) {{",
        f'    Call c = call_begin("{scheme_name(name)}", args, {scheme_index}u);',
        *(f"    {a}" for a in arguments),
        "    if (!c.failed) {",
        *(f"        {line}" for line in body),
        "    }",
        "    return call_end(&c, out);",
        "}",
    ])  # fmt: skip


def scheme_name(name):
    return name.replace("_", "-")


def constants(text):
    """Yields (name, is_string) for every #define that is a plain integer or string."""
    seen = set()
    for name, value in re.findall(r"^\s*#\s*define\s+(SQLITE_\w+)[ \t]+(\S.*?)\s*$", text, flags=re.M):
        integer = re.fullmatch(r"(0x[0-9a-fA-F]+|\d+|SQLITE_[A-Z0-9_]+|<<|[-|()\s])+", value)
        if name not in seen and (integer or re.fullmatch(r'"[^"]*"', value)):
            seen.add(name)
            yield name, not integer


def generate(header):
    always, conditional = split_header(header)
    bound, bodies, skipped = [], [], {}
    for name, result, parameters, deprecated in functions(always):
        if name not in HANDWRITTEN:
            try:
                if deprecated:
                    raise Skip("deprecated")
                bodies.append(generate_function(name, result, parameters))
            except Skip as why:
                skipped.setdefault(str(why), []).append(name)
                continue
        bound.append(name)
    for name, *_, deprecated in functions(conditional):
        skipped.setdefault("deprecated" if deprecated else "left out of this build", []).append(name)
    if missing := HANDWRITTEN - set(bound):
        sys.exit(f"error: sqlite3.h no longer declares {', '.join(sorted(missing))}; "
                 "update sqlite/src/sqlite_scheme.c and HANDWRITTEN in sqlite/update.py")  # fmt: skip

    # SQLITE_TEXT and SQLITE_VERSION sit next to an #ifdef, not behind one that this build turns off.
    integers, strings = [], []
    for name, is_string in constants(always):
        (strings if is_string else integers).append(name)
    integers += [n for n, is_string in constants(conditional) if n == "SQLITE_TEXT" and not is_string]

    comment = ["/*", " * Generated by sqlite/update.py from sqlite/vendor/sqlite3.h. Do not edit.", " *", " * Not bound:"]
    for reason, names in sorted(skipped.items()):
        comment += [" *", f" *   {reason}:"]
        comment += textwrap.wrap(", ".join(names), 100, initial_indent=" *     ", subsequent_indent=" *     ")
    comment.append(" */")
    return "\n".join([
        *comment,
        "",
        "\n\n".join(bodies),
        "",
        "static const struct {",
        "    const char*         name;",
        "    SummaSchemeNativeFn fn;",
        "} PROCEDURES[] = {",
        *(f'    {{"{scheme_name(n)}", scm_{n}}},' for n in bound),
        "};",
        "",
        "static const struct {",
        "    const char* name;",
        "    int64_t     value;",
        "} INTEGERS[] = {",
        *(f'    {{"{n}", {n}}},' for n in integers),
        "};",
        "",
        "static const struct {",
        "    const char* name;",
        "    const char* value;",
        "} STRINGS[] = {",
        *(f'    {{"{n}", {n}}},' for n in strings),
        "};",
        "",
    ])  # fmt: skip


def bound_names(bindings):
    return set(re.findall(r'^    \{"([\w-]+)", \w+\},$', bindings, flags=re.M))


# ── Commands ──────────────────────────────────────────────────────────────────


def version_of(header):
    return re.search(r'^#define SQLITE_VERSION\s+"([\d.]+)"', header, flags=re.M).group(1)


def version_key(version):
    return tuple(int(part) for part in version.split("."))


def find_release(page):
    """Returns (version, path, size, SHA3-256) of the amalgamation from the download page's CSV."""
    match = re.search(r"^PRODUCT,([\d.]+),(\d+/sqlite-amalgamation-\d+\.zip),(\d+),([0-9a-f]{64})", page, flags=re.M)
    if not match:
        sys.exit(f"error: {SITE}download.html lists no amalgamation; its CSV format may have changed, "
                 "so check find_release in sqlite/update.py")  # fmt: skip
    return match.group(1), match.group(2), int(match.group(3)), match.group(4)


def fetch(url):
    try:
        with urllib.request.urlopen(url, timeout=60) as response:
            return response.read()
    except (urllib.error.URLError, TimeoutError) as error:
        sys.exit(f"error: cannot download {url}: {error}; check the connection and run this again")


def update():
    ours = version_of(HEADER.read_text())
    version, path, size, sha3 = find_release(fetch(SITE + "download.html").decode())
    if version == ours:
        print(f"SQLite {ours} is current")
        return
    if version_key(version) < version_key(ours):
        sys.exit(f"error: {SITE} lists {version}, older than the vendored {ours}. A release may have been "
                 "withdrawn; if so, restore the older sqlite/vendor files from git by hand")  # fmt: skip

    archive = fetch(SITE + path)
    if len(archive) != size or hashlib.sha3_256(archive).hexdigest() != sha3:
        sys.exit(f"error: {path} does not match the size and SHA3-256 on the download page; run this again later")
    folder = Path(path).stem
    with zipfile.ZipFile(io.BytesIO(archive)) as files:
        source, header = files.read(f"{folder}/sqlite3.c"), files.read(f"{folder}/sqlite3.h")
    if version_of(header.decode()) != version:
        sys.exit(f"error: {path} contains SQLite {version_of(header.decode())}, not {version}")

    bindings = generate(header.decode())
    if lost := bound_names(BINDINGS.read_text()) - bound_names(bindings):
        sys.exit(f"error: SQLite {version} would remove these from (summa sqlite): {', '.join(sorted(lost))}. "
                 "Vendor it by hand, then run sqlite/update.py --generate")  # fmt: skip
    SOURCE.write_bytes(source)
    HEADER.write_bytes(header)
    BINDINGS.write_text(bindings)
    print(f"updated SQLite {ours} to {version}")


SAMPLE = """
#ifndef SQLITE3_H
#define SQLITE3_H
#define SQLITE_VERSION "3.99.1"
#define SQLITE_BUSY 5 /* a comment */
#define SQLITE_BUSY_MORE (SQLITE_BUSY | (2<<8))
#define SQLITE_STATIC ((sqlite3_destructor_type)0)
SQLITE_API int sqlite3_exec(sqlite3*, const char *sql, int (*callback)(void*,int,char**,char**), void *, char **errmsg);
SQLITE_API sqlite3_int64 sqlite3_new_counter(sqlite3 *db, unsigned mode, char const *zName);
SQLITE_API int sqlite3_prepare_v2(sqlite3 *db, const char *zSql, int nByte, sqlite3_stmt **ppStmt, const char **pzTail);
SQLITE_API int sqlite3_new_text(sqlite3_stmt*, const char*, int);
SQLITE_API int sqlite3_new_status(sqlite3*, int *pCurrent);
SQLITE_API char *sqlite3_new_string(sqlite3*);
SQLITE_API sqlite3_stmt *sqlite3_new_statement(sqlite3*);
SQLITE_API int sqlite3_new_hook(sqlite3*, int(*)(void*,int), void*);
SQLITE_API int sqlite3_new_pointer(sqlite3_stmt*, const void*);
SQLITE_API int sqlite3_new_struct(sqlite3_thing *p);
SQLITE_API int sqlite3_new_format(int, ...);
SQLITE_API void sqlite3_stmt_destroy(sqlite3_stmt*);
SQLITE_API int sqlite3_new_name16(sqlite3*);
SQLITE_API SQLITE_DEPRECATED int sqlite3_old(sqlite3*);
#ifdef SQLITE_ENABLE_THING
#define SQLITE_THING 1
SQLITE_API int sqlite3_thing(sqlite3*);
#endif
#endif /* SQLITE3_H */
"""


def self_check():
    """New functions are merged unread, so each kind of unsafe one must be skipped."""
    global HANDWRITTEN
    HANDWRITTEN, saved = {"sqlite3_exec"}, HANDWRITTEN
    text = generate(SAMPLE)
    HANDWRITTEN = saved
    assert bound_names(text) == {
        "sqlite3-exec", "sqlite3-new-counter", "sqlite3-prepare-v2",
        "SQLITE_BUSY", "SQLITE_BUSY_MORE", "SQLITE_VERSION",
    }, bound_names(text)  # fmt: skip
    assert "sqlite3_new_counter(a0, a1, a2)" in text
    assert "sqlite3_prepare_v2(a0, a1.data, (int)a1.length, &o0, &o1)" in text
    assert version_of(SAMPLE) == "3.99.1" and version_key("3.9.0") < version_key("3.10.0")
    page = f"x\nPRODUCT,3.99.1,2030/sqlite-amalgamation-3990100.zip,12,{'a' * 64}\n"
    assert find_release(page) == ("3.99.1", "2030/sqlite-amalgamation-3990100.zip", 12, "a" * 64)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--generate", action="store_true", help="only rewrite the bindings, without the network")
    mode.add_argument("--check", action="store_true", help="fail if the bindings are stale, without the network")
    options = parser.parse_args()
    if not HEADER.exists():
        sys.exit(f"error: {HEADER} is missing; restore it with: git checkout -- sqlite/vendor")
    if options.generate:
        BINDINGS.write_text(generate(HEADER.read_text()))
    elif options.check:
        self_check()
        if not BINDINGS.exists() or BINDINGS.read_text() != generate(HEADER.read_text()):
            sys.exit(f"error: {BINDINGS.relative_to(ROOT.parent)} is stale; run: python3 sqlite/update.py --generate")
    else:
        update()


if __name__ == "__main__":
    main()
