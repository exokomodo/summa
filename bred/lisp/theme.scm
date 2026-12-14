; Bred theme helpers (customize via bred/set-theme-color! in user init.scm)

(define (bred/theme-preset-default!)
  (bred/reset-theme-colors!)
  (bred/message! "Theme preset: default"))

(define (bred/theme-preset-amber!)
  (bred/set-theme-color! "accent" 255 184 108 255)
  (bred/set-theme-color! "cursor-bg" 255 184 108 255)
  (bred/message! "Theme preset: amber"))
