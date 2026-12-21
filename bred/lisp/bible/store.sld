; Translations: the download catalog, the data directory, loading USFM/zip/VPL sources, and downloads.
(define-library (bible store)
  (export bible-catalog
          bible-catalog-entry
          catalog-id
          catalog-name
          catalog-megabytes
          bible-data-dir
          bible-set-data-dir!
          bible-set-url!
          bible-installed?
          bible-downloading
          bible-download!
          bible-load-source
          translation?
          translation-id
          translation-name
          translation-label
          translation-bible
          translation-local?
          bible-translations
          bible-loaded
          bible-load-local!
          bible-load-installed)
  (import (scheme base)
          (scheme char)
          (scheme file)
          (scheme list)
          (scheme process-context)
          (summa crypto)
          (summa json)
          (summa usfm)
          (summa zip)
          (bred core)
          (bred http))
  (begin
    ; ── Catalog: public-domain USFM archives ──

    (define-record-type <catalog-entry>
      (make-entry id name label url mirror megabytes lxx?)
      catalog-entry?
      (id catalog-id)
      (name catalog-name)
      (label catalog-label)
      (url catalog-url)
      (mirror catalog-mirror)
      (megabytes catalog-megabytes)
      (lxx? catalog-lxx?))

    (define bible-catalog
      (list (make-entry "bsb" "Berean Standard Bible" "BSB"
                        "https://ebible.org/Scriptures/engbsb_usfm.zip" "https://bereanbible.com/bsb_usfm.zip" 2.9 #f)
            (make-entry "kjv" "King James Version (66 books)" "KJV"
                        "https://ebible.org/Scriptures/eng-kjv2006_usfm.zip" #f 2.4 #f)
            (make-entry "kjv-apoc" "King James Version + Apocrypha" "KJV+A"
                        "https://ebible.org/Scriptures/eng-kjv_usfm.zip" #f 2.8 #f)
            (make-entry "brenton" "Brenton Septuagint Translation (1851)" "LXX"
                        "https://ebible.org/Scriptures/eng-Brenton_usfm.zip" #f 1.4 #t)))

    (define (bible-catalog-entry id)
      (find (lambda (e) (string-ci=? id (catalog-id e))) bible-catalog))

    ; ── Data directory ──

    (define (default-data-dir)
      (define (env name)
        (let ((v (get-environment-variable name)))
          (and v (not (string=? v "")) v)))
      (cond
        ((env "BRED_BIBLE_DATA_DIR") => values)
        ((env "XDG_DATA_HOME") => (lambda (d) (string-append d "/exokomodo/bred/bible")))
        ((env "HOME") => (lambda (d) (string-append d "/.local/share/exokomodo/bred/bible")))
        (else ".bred-bible")))

    (define data-dir #f)
    (define url-overrides '())

    (define (bible-data-dir)
      (or data-dir (default-data-dir)))

    (define (bible-set-data-dir! dir)
      (set! data-dir (and dir (not (string=? dir "")) dir))
      #t)

    ; Downloads `id` from `url` instead of the catalog address; #f restores it.
    (define (bible-set-url! id url)
      (set! url-overrides (cons (cons (string-downcase id) url) url-overrides))
      #t)

    (define (translation-dir id)
      (string-append (bible-data-dir) "/" id))

    (define (bible-installed? id)
      (file-exists? (string-append (translation-dir id) "/manifest.json")))

    ; ── Files ──

    (define (ends-with? s suffix)
      (let ((n (string-length s)) (k (string-length suffix)))
        (and (>= n k) (string-ci=? suffix (substring s (- n k) n)))))

    (define (usfm-name? name)
      (or (ends-with? name ".usfm") (ends-with? name ".sfm")))

    (define (basename path)
      (let loop ((i (- (string-length path) 1)))
        (cond
          ((< i 0) path)
          ((char=? (string-ref path i) #\/) (substring path (+ i 1) (string-length path)))
          (else (loop (- i 1))))))

    (define (read-bytes path)
      (call-with-port (open-binary-input-file path)
        (lambda (port)
          (let loop ((chunks '()))
            (let ((bv (read-bytevector 65536 port)))
              (if (eof-object? bv)
                  (apply bytevector-append (reverse chunks))
                  (loop (cons bv chunks))))))))

    (define (write-bytes path bv)
      (call-with-port (open-binary-output-file path)
        (lambda (port) (write-bytevector bv port))))

    (define (directory? path)
      (and (bred/directory-files path) #t))

    ; ── Loading ──

    ; Adds every text that parses as a scripture book. Returns the bible, or #f (freed) when none did.
    (define (bible-from-books texts)
      (let* ((bible (usfm-bible-make))
             (added (count (lambda (text) (usfm-bible-add-book! bible text)) texts)))
        (if (> added 0)
            (begin (usfm-bible-sort! bible) bible)
            (begin (usfm-bible-free! bible) #f))))

    (define (manifest-lxx? dir)
      (let ((path (string-append dir "/manifest.json")))
        (and (file-exists? path)
             (guard (e (#t #f))
               (let ((cell (assoc "is_lxx" (string->json (utf8->string (read-bytes path))))))
                 (and cell (eq? (cdr cell) #t)))))))

    (define (load-dir dir)
      (let* ((sub (string-append dir "/usfm"))
             (scan (if (directory? sub) sub dir))
             (names (filter (lambda (n) (and (usfm-name? n) (not (char=? (string-ref n 0) #\.))))
                            (bred/directory-files scan)))
             (bible (bible-from-books (map (lambda (n) (read-bytes (string-append scan "/" n))) names))))
        (cond
          (bible
           (if (manifest-lxx? dir) (usfm-bible-set-lxx! bible #t))
           bible)
          (else
           (let loop ((names (bred/directory-files dir)))
             (cond
               ((null? names) #f)
               ((or (ends-with? (car names) ".txt") (ends-with? (car names) ".vpl"))
                (or (usfm-bible-from-vpl (read-bytes (string-append dir "/" (car names))))
                    (loop (cdr names))))
               (else (loop (cdr names)))))))))

    (define (load-zip path)
      (bible-from-books (map cdr (filter (lambda (e) (usfm-name? (car e))) (zip-read-all path)))))

    ; A directory of USFM files (or one holding usfm/), a .zip of them, one .usfm file, or VPL text.
    ; Returns a bible handle, or #f.
    (define (bible-load-source path)
      (guard (e (#t #f))
        (cond
          ((directory? path) (load-dir path))
          ((not (file-exists? path)) #f)
          ((ends-with? path ".zip") (load-zip path))
          ((usfm-name? path) (bible-from-books (list (read-bytes path))))
          (else (usfm-bible-from-vpl (read-bytes path))))))

    ; ── Loaded translations ──

    (define-record-type <translation>
      (make-translation id name label bible local?)
      translation?
      (id translation-id)
      (name translation-name)
      (label translation-label)
      (bible translation-bible)
      (local? translation-local?))

    (define loaded '())

    (define (bible-translations) loaded)

    (define (bible-loaded id)
      (find (lambda (t) (string-ci=? id (translation-id t))) loaded))

    (define (remember! tr)
      (let ((old (bible-loaded (translation-id tr))))
        (if old (usfm-bible-free! (translation-bible old)))
        (set! loaded (cons tr (remove (lambda (t) (eq? t old)) loaded)))
        tr))

    (define (short-label id)
      (string-upcase (if (> (string-length id) 6) (substring id 0 6) id)))

    ; Returns the translation, or #f when nothing at `path` could be read.
    (define (bible-load-local! id path name)
      (let ((bible (bible-load-source path)))
        (and bible (remember! (make-translation id (or name id) (short-label id) bible #t)))))

    ; The translation `id` from memory, else from the data directory, else #f.
    (define (bible-load-installed id)
      (or (bible-loaded id)
          (and (bible-installed? id)
               (let ((bible (bible-load-source (translation-dir id)))
                     (entry (bible-catalog-entry id)))
                 (and bible
                      (begin
                        (if (and entry (catalog-lxx? entry)) (usfm-bible-set-lxx! bible #t))
                        (remember! (make-translation id
                                                     (if entry (catalog-name entry) id)
                                                     (if entry (catalog-label entry) (short-label id))
                                                     bible
                                                     #f))))))))

    ; ── Downloads ──

    (define downloading #f)

    ; The id being downloaded, or #f.
    (define (bible-downloading) downloading)

    (define (file-record name bytes)
      (list (cons "name" name)
            (cons "sha256" (hex-encode (sha256 bytes)))
            (cons "bytes" (bytevector-length bytes))))

    ; Unpacks the archive into the data directory. Returns #f, or why it failed.
    (define (install! entry url zip)
      (let* ((dir (translation-dir (catalog-id entry)))
             (usfm-dir (string-append dir "/usfm"))
             (files (filter (lambda (e) (usfm-name? (car e)))
                            (guard (e (#t '())) (zip-read-all zip)))))
        (cond
          ((null? files) "the archive contains no .usfm or .sfm files")
          ((not (bred/make-directory! usfm-dir)) (string-append "cannot create " usfm-dir))
          (else
           (let ((records (map (lambda (f)
                                 (let ((name (basename (car f))))
                                   (write-bytes (string-append usfm-dir "/" name) (cdr f))
                                   (file-record name (cdr f))))
                               files)))
             (call-with-output-file (string-append dir "/manifest.json")
               (lambda (port)
                 (write-string
                   (json->string
                     (list (cons "version" 1)
                           (cons "id" (catalog-id entry))
                           (cons "name" (catalog-name entry))
                           (cons "source_url" url)
                           (cons "zip_sha256" (hex-encode (sha256 zip)))
                           (cons "is_lxx" (catalog-lxx? entry))
                           (cons "file_count" (length records))
                           (cons "files" records))
                     #t)
                   port)))
             #f)))))

    ; Downloads and installs a catalog translation in the background, then calls (on-done error), where error
    ; is #f on success or a message.
    (define (bible-download! entry on-done)
      (if downloading
          (on-done "another Bible download is running")
          (let ((override (assoc (catalog-id entry) url-overrides)))
            (set! downloading (catalog-id entry))
            (let try ((urls (if (and override (cdr override))
                                (list (cdr override))
                                (filter values (list (catalog-url entry) (catalog-mirror entry))))))
              (define (failed why)
                (if (pair? (cdr urls))
                    (try (cdr urls))
                    (begin (set! downloading #f) (on-done why))))
              (http-request "GET" (car urls)
                #:binary #t
                #:timeout 600
                #:on-response
                (lambda (response)
                  (let ((status (cdr (assq 'status response))))
                    (if (= status 200)
                        (let ((why (guard (e (#t (if (error-object? e) (error-object-message e) "install failed")))
                                     (install! entry (car urls) (cdr (assq 'body response))))))
                          (if why
                              (failed why)
                              (begin (set! downloading #f) (on-done #f))))
                        (failed (string-append "HTTP " (number->string status))))))
                #:on-error (lambda (err) (failed (cdr (assq 'message err)))))))))))
