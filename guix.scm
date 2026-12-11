; Use-modules for a local cmake package. Evaluate with:
;   guix shell -D -f guix.scm
;   guix build -f guix.scm
(use-modules (guix packages)
             (guix gexp)
             (guix git-download)
             (guix build-system cmake)
             ((guix licenses) #:prefix license:)
             (gnu packages audio)
             (gnu packages gl)
             (gnu packages linux)
             (gnu packages pkg-config)
             (gnu packages sdl)
             (gnu packages xorg))

(define %source-dir (dirname (current-filename)))

(define (maybe-git-predicate dir)
  (let ((pred (false-if-exception (git-predicate dir))))
    (or pred (const #t))))

(package
  (name "synth")
  (version "0.1.0")
  (source (local-file %source-dir
                      "synth-checkout"
                      #:recursive? #t
                      #:select? (maybe-git-predicate %source-dir)))
  (build-system cmake-build-system)
  (arguments
   (list #:build-type "Release"
         #:tests? #t
         #:configure-flags #~(list "-DCMAKE_BUILD_TYPE=Release")))
  (native-inputs (list pkg-config))
  (inputs (list sdl2 mesa alsa-lib libx11))
  (home-page "https://localhost/synth")
  (synopsis "Multitimbral software synthesizer")
  (description
   "Synth is a 1–8 voice software synthesizer for GNU/Linux.  Phase 1
provides one voice (oscillator, envelope, amp), an offline renderer, and
an optional SDL2/OpenGL panel.")
  (license license:gpl3+))
