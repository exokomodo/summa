; Bred Scheme init library loaded from disk on startup.
; Edit files in bred/lisp/ or ~/.config/bred/init.scm and run M-x reload-init.

(bred/load-file "helpers.scm")
(bred/load-file "theme.scm")
(bred/load-file "modes.scm")
(bred/load-file "project.scm")
(bred/load-file "commands.scm")
(bred/load-file "keybindings.scm")
(bred/load-file "scratch.scm")
(bred/load-file "bagit/main.scm")
