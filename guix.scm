; Use-modules for a local cmake package. Evaluate with:
;   guix shell -D -f guix.scm
;   guix build -f guix.scm
(use-modules (guix packages)
             (guix gexp)
             (guix git-download)
             (guix build-system cmake)
             ((guix licenses) #:prefix license:)
             (gnu packages audio)
             (gnu packages cmake)
             (gnu packages commencement)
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
  (version "0.9.0")
  (source (local-file %source-dir
                      "synth-checkout"
                      #:recursive? #t
                      #:select? (maybe-git-predicate %source-dir)))
  (build-system cmake-build-system)
  (arguments
   (list #:build-type "Release"
         #:tests? #t
         #:configure-flags #~(list "-DCMAKE_BUILD_TYPE=Release")))
  (native-inputs (list pkg-config cmake gcc-toolchain))
  (inputs (list sdl2 mesa glu alsa-lib
                libx11 libxext libxrandr libxcursor libxi
                libxinerama libxxf86vm))
  (home-page "https://github.com/mauriciosantoshoyos-hub/synthia")
  (synopsis "Multitimbral software synthesizer")
  (description
   "Synthia is a software synthesizer with one to eight tracks, each with its
own oscillator, filters, ten effects, arpeggiator and sequencer.  It plays from
ALSA MIDI keyboards, the computer keyboard or the mouse, and can render to WAV
files without a sound card.")
  (license (list license:gpl3+
                 license:expat            ; Dear ImGui, nlohmann/json, doctest
                 license:silofl1.1)))     ; the Inter font
