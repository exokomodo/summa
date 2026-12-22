;;; shell.scm — the Shell mode: sh, bash and zsh scripts and rc files.
;;; Regexes see bytes: [\x00- \x80-\xff] is the former C tokenizer's "<= ' '" on a signed char, so UTF-8 counts as
;;; space.

(bred/define-mode! "Shell"
  #:file-patterns '(".bashrc" ".zshrc" ".profile" ".bash_profile" ".zprofile" "*.sh" "*.bash" "*.zsh")
  #:shebangs '("sh" "bash" "zsh" "dash" "ksh" "ash")
  #:comment "# ")

(bred/define-highlighter! "Shell"
  '(("^#!.*" preproc)
    ;; # starts a comment only at the start of a line or after a space or ;, which stays an operator.
    ("(?:^|[\\x00- \\x80-\\xff]|(;))(#.*)" (operator comment))
    ;; Strings span lines; only double quotes have escapes.
    ("\"" string #:end "\"" #:escape "\\\\.")
    ("'" string #:end "'")
    ("\\$(?:\\{[^}]*\\}?|[?@*#$!0-9]|[A-Za-z0-9_]*)" builtin)
    ("0[xX][0-9a-fA-F_]*|0[oO][0-7_]*|0[bB][01_]*|[0-9][0-9_]*(?:\\.[0-9][0-9_]*)?(?:[eE][+-]?[0-9_]*)?" number)
    ;; A name right before = is being assigned.
    ("([A-Za-z_][A-Za-z0-9_]*)(=)" (type operator))
    ("[A-Za-z_][A-Za-z0-9_]*" default
     #:words ((keyword "if" "then" "elif" "else" "fi" "for" "in" "while" "until" "do" "done" "case" "esac" "select"
                       "function" "return" "break" "continue" "local" "export" "readonly" "unset" "shift" "trap"
                       "exit")
              (builtin "echo" "printf" "cd" "pwd" "ls" "test" "source" "eval" "exec" "read" "set" "alias" "type"
                       "command" "true" "false" "grep" "sed" "awk" "find" "xargs" "mkdir" "rm" "cp" "mv" "cat"
                       "chmod" "git" "make" "bazel")))
    ;; Any other printable byte is an operator of its own.
    ("[!-\\x7f]" operator)))
