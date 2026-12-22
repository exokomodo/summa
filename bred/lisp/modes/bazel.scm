;;; bazel.scm — the Bazel (Starlark) mode: BUILD files, MODULE.bazel and .bzl.
;;; Regexes see bytes: [\x00- \x80-\xff] is the former C tokenizer's "<= ' '" on a signed char, so UTF-8 counts as
;;; space.

(bred/define-mode! "Bazel"
  #:file-patterns '("BUILD" "BUILD.bazel" "MODULE.bazel" "WORKSPACE" "WORKSPACE.bazel" "*.bzl")
  #:comment "# ")

(bred/define-highlighter! "Bazel"
  '(("#.*" comment)
    ;; Triple-quoted strings span lines and have no escapes.
    ("\"\"\"" string #:end "\"\"\"")
    ("'''" string #:end "'''")
    ;; Other strings end with the line; a backslash at its end escapes nothing.
    ("\"(?:[^\"\\\\]|\\\\.?)*\"?" string)
    ("'(?:[^'\\\\]|\\\\.?)*'?" string)
    ("0[xX][0-9a-fA-F]*[uUlLfF]*|0[bB][01]*[uUlLfF]*|[0-9][0-9.]*(?:[eE][+-]?[0-9]*)?[uUlLfF]*" number)
    ("[A-Za-z_][A-Za-z0-9_]*" default
     #:words ((keyword "def" "if" "elif" "else" "for" "in" "return" "and" "or" "not" "load" "pass" "break" "continue")
              (builtin "cc_library" "cc_binary" "cc_test" "genrule" "glob" "select" "exports_files" "package"
                       "module" "bazel_dep" "len" "range" "str")
              (constant "True" "False" "None")))
    ;; Any other printable byte is an operator of its own.
    ("[!-\\x7f]" operator)))
