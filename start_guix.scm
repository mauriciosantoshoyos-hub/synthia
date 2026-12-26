#!/usr/bin/env -S guile --no-auto-compile -s
!#
;;; Get the newest Synthia, build ./output/bin/synth via `guix shell -D -f guix.scm` when it is
;;; missing or older than the source, then run it.
;;;
;;;   ./start_guix.scm                 # update, build if needed, then launch the GUI
;;;   ./start_guix.scm --rebuild       # build again from nothing, then launch
;;;   ./start_guix.scm --no-update     # leave the source as it is
;;;   ./start_guix.scm -- --help       # extra args go to synth (after --)
;;;
;;; The first run downloads the toolchain and SDL2. Later runs start at once unless you changed
;;; or pulled something; then only the changed files are compiled.

(use-modules (ice-9 match)
             (ice-9 format)
             (ice-9 ftw)
             (ice-9 rdelim)
             (ice-9 popen)
             (srfi srfi-1))

(define (repo-root)
  (dirname (canonicalize-path (or (current-filename) "."))))

(define (exit-ok? st)
  ;; status:exit-val is #f when a signal ended the command.
  (eqv? 0 (status:exit-val st)))

(define (invoke . args)
  (format (current-error-port) "+ ~a~%" (string-join args " "))
  (let ((st (apply system* args)))
    (unless (exit-ok? st)
      (format (current-error-port) "command failed: ~a~%" (string-join args " "))
      (exit (or (status:exit-val st) 1)))))

;; An update that isn't possible is no reason not to play: you may be offline, or be changing files.
(define (update root)
  (format (current-error-port) "Looking for updates...~%")
  (unless (false-if-exception
            (exit-ok? (system* "git" "-C" root "pull" "--ff-only")))
    (format (current-error-port)
            "No update this time: you are offline, or files here were changed. Going on with what is here.~%")))

(define (nproc)
  (or (getenv "CMAKE_BUILD_PARALLEL_LEVEL")
      (false-if-exception
        (let* ((p (open-input-pipe "nproc"))
               (n (read-line p)))
          (close-pipe p)
          (and (string? n) n)))
      "4"))

(define (symlink? path)
  ;; A link that points nowhere counts too: `guix gc` may have removed its target.
  (let ((st (false-if-exception (lstat path))))
    (and st (eq? 'symlink (stat:type st)))))

(define (ensure-writable-prefix prefix)
  ;; `guix build -r output` leaves a store symlink; cmake cannot install there.
  (when (symlink? prefix)
    (delete-file prefix)))

(define (guix-dev guix.scm . args)
  ;; Extra packages by name so we don't import (gnu packages make).
  (apply invoke "guix" "shell" "-D" "-f" guix.scm "make" "--" args))

(define (build-into root prefix)
  (ensure-writable-prefix prefix)
  (let ((guix.scm (string-append root "/guix.scm"))
        (build-dir (string-append root "/.build-guix"))
        (jobs (nproc)))
    (guix-dev guix.scm
              "cmake" "-S" root "-B" build-dir
              "-DCMAKE_BUILD_TYPE=Release"
              (string-append "-DCMAKE_INSTALL_PREFIX=" prefix))
    (guix-dev guix.scm "cmake" "--build" build-dir "-j" jobs)
    (guix-dev guix.scm "cmake" "--install" build-dir)))

(define (synth-bin prefix)
  (string-append prefix "/bin/synth"))

(define (newest-change path)
  ;; Time of the latest change to a file or anything in a folder; 0 when there is none.
  (file-system-fold (const #t)                              ; enter every folder
                    (lambda (file st latest) (max latest (stat:mtime st)))
                    (lambda (dir st latest) latest)
                    (lambda (dir st latest) latest)
                    (lambda (file st latest) latest)
                    (lambda (file st errno latest) latest)
                    0
                    path))

(define (up-to-date? root bin)
  (and (file-exists? bin)
       (access? bin X_OK)
       (let ((built (stat:mtime (stat bin))))
         (every (lambda (name)
                  (<= (newest-change (string-append root "/" name)) built))
                '("CMakeLists.txt" "guix.scm" "src" "third_party" "presets" "maps" "data" "tests")))))

(define (delete-tree path)
  (when (file-exists? path)
    (invoke "rm" "-rf" path)))

;; Git puts a new file in this one's place and leaves the open one alone, so an update of it counts from the next time.
(define (main args)
  (match args
    (("--no-update" . rest) (start rest))
    (_ (update (repo-root)) (start args))))

(define (start args)
  (let* ((root (repo-root))
         (prefix (string-append root "/output"))
         (bin (synth-bin prefix)))
    (match args
      (("--rebuild" . rest)
       (delete-tree (string-append root "/.build-guix"))
       (build-into root prefix)
       (start rest))
      (("--no-update" . rest)
       (start rest))
      (("--" . rest)
       (start rest))
      (rest
       (unless (up-to-date? root bin)
         (format (current-error-port)
                 "~a is missing or out of date; building with guix shell -D -f guix.scm~%" bin)
         (build-into root prefix)
         ;; Installing keeps the time of an unchanged binary, which would look out of date forever.
         (when (file-exists? bin) (utime bin)))
       (unless (and (file-exists? bin) (access? bin X_OK))
         (format (current-error-port)
                 "build finished but ~a is missing (SDL2/OpenGL not found?)~%" bin)
         (exit 1))
       (format (current-error-port) "+ ~a~{ ~a~}~%" bin rest)
       (apply execl bin bin rest)))))

(main (cdr (command-line)))
