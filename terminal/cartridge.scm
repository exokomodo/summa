;;; Summa Terminal Emulator — Loadable Komodo Cartridge
(import (scheme base)
        (summa terminal kernel))

(define (km-init)
  (terminal-send! "echo KOMODO_TERMINAL_CARTRIDGE\r"))

(define (km-update dt)
  (terminal-pump!))

(define (km-draw)
  (km/clear 14 17 24 255)
  (terminal-render! 4.0 4.0 (- (km/width) 8.0) (- (km/height) 8.0)))
