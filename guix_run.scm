#!/usr/bin/env -S guile --no-auto-compile -s
!#
;;; Build ./output/bin/synth via `guix shell -D -f guix.scm` when missing, then run it.
;;;
;;;   ./guix_run.scm                 # build if needed, then launch the GUI
;;;   ./guix_run.scm --rebuild       # force a rebuild, then launch
;;;   ./guix_run.scm -- --help       # extra args go to synth (after --)
;;;
;;; First run downloads the toolchain and SDL2; later runs just exec the binary.

(use-modules (ice-9 match)
             (ice-9 format)
             (ice-9 rdelim)
             (ice-9 popen)
             (srfi srfi-1))

(define (repo-root)
  (dirname (canonicalize-path (or (current-filename) "."))))

(define (exit-ok? st)
  (and st (zero? (status:exit-val st))))

(define (invoke . args)
  (format (current-error-port) "+ ~a~%" (string-join args " "))
  (let ((st (apply system* args)))
    (unless (exit-ok? st)
      (format (current-error-port) "command failed: ~a~%" (string-join args " "))
      (exit (or (status:exit-val st) 1)))))

(define (nproc)
  (or (getenv "CMAKE_BUILD_PARALLEL_LEVEL")
      (false-if-exception
        (let* ((p (open-input-pipe "nproc"))
               (n (read-line p)))
          (close-pipe p)
          (and (string? n) n)))
      "4"))

(define (symlink? path)
  (and (file-exists? path)
       (eq? 'symlink (stat:type (lstat path)))))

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

(define (main args)
  (let* ((root (repo-root))
         (prefix (string-append root "/output"))
         (bin (synth-bin prefix)))
    (match args
      (("--rebuild" . rest)
       (build-into root prefix)
       (main rest))
      (("--" . rest)
       (main rest))
      (rest
       (unless (and (file-exists? bin) (access? bin X_OK))
         (format (current-error-port)
                 "no ~a; building with guix shell -D -f guix.scm~%" bin)
         (build-into root prefix))
       (unless (and (file-exists? bin) (access? bin X_OK))
         (format (current-error-port)
                 "build finished but ~a is missing (SDL2/OpenGL not found?)~%" bin)
         (exit 1))
       (format (current-error-port) "+ ~a~{ ~a~}~%" bin rest)
       (apply execl bin bin rest)))))

(main (cdr (command-line)))
