# Publish a release on GitHub

A release is a page on GitHub with a version number, a text, and finished programs to download. People can then use Synthia without building it.

You make one file for each system:

| File | Made on | Runs on |
|---|---|---|
| `Synthia-0.9.0-Windows.zip` | Windows | Windows 10 and 11 (64-bit) |
| `Synthia-0.9.0-macOS-Intel.zip` | your Intel Mac | macOS 11 or newer; on Macs with Apple chips through Apple's Rosetta |
| `Synthia-0.9.0-Linux.tar.gz` | your Guix computer | Ubuntu 22.04, Debian 12, Fedora 36, and newer |

You don't need all of them: a release with only one is fine. GitHub adds the source code to every release by itself.

Everywhere below, write your version number instead of `0.9.0`.

## 1. Set the version number

**Skip this for the first release.** The number is 0.9.0 already.

1. In `CMakeLists.txt`, change the number in this line near the top:
   ```
   project(synth VERSION 0.9.0 LANGUAGES CXX)
   ```
2. In `guix.scm`, change it in this line:
   ```
   (version "0.9.0")
   ```
3. Save both, and send them to GitHub:
   ```
   git commit -am "Version 0.9.1"
   git push
   ```

Raise the last number for fixes (0.9.1), and the middle one for new features (0.10.0).

Don't push anything else until the release is out. Then all files are made from the same source.

## 2. Make the file for Windows

1. Open the folder `synthia`, the one with `start_win.bat` in it.
2. Click into the address bar at the top of the window, type `cmd`, and press Enter. A black window opens.
3. Get the newest version and build it:
   ```
   .\start_win.bat --no-start
   ```
4. When it says *Done*, paste these lines:
   ```
   rmdir /s /q .win\release
   xcopy Synthia-Windows .win\release\Synthia-Windows /E /I /Q
   rmdir /s /q .win\release\Synthia-Windows\portable
   mkdir .win\release\Synthia-Windows\portable
   C:\Windows\System32\tar -a -cf Synthia-0.9.0-Windows.zip -C .win\release Synthia-Windows
   ```

`Synthia-0.9.0-Windows.zip` is now in the folder `synthia`.

**Don't zip `Synthia-Windows` yourself.** Its folder `portable` has your own settings and presets in it. The lines above make a copy in which `portable` is empty. The first time, the first line says that it can't find something; that is fine.

## 3. Make the file for macOS

1. Open Terminal. Type `cd` and a space, drag the folder `synthia` into the window, and press Enter.
2. Get the newest version and build it:
   ```
   ./start_macos.command --no-start
   ```
3. When it says *Done*, make the file:
   ```
   ditto -c -k --keepParent Synthia.app Synthia-0.9.0-macOS-Intel.zip
   ```

`Synthia-0.9.0-macOS-Intel.zip` is now in the folder `synthia`. Your own settings are not in it, because they are never inside the app. On a Mac with an Apple chip, call the file `…-macOS-Apple.zip`; that one doesn't run on Intel Macs.

## 4. Make the file for Linux

This works on Guix, although the file is for other Linux systems. It needs `podman`, which builds the program inside a small Ubuntu 22.04. That way it runs on that system and on newer ones.

1. Open a terminal, and go to the folder `synthia`:
   ```
   cd synthia
   ```
2. Get the newest version, and make the file:
   ```
   git pull
   tools/release_linux.sh
   ```

It takes some minutes. When it says *Done*, `Synthia-0.9.0-Linux.tar.gz` is in the folder `synthia`. Your own settings are not in it.

People on Guix can't start this file, because Guix keeps its libraries in other places. They use `start_guix.scm`.

## 5. Publish it

1. Open <https://github.com/mauriciosantoshoyos-hub/synthia/releases> and sign in.
2. Click **Draft a new release**.
3. Click **Choose a tag**, type `v0.9.0`, and click **Create new tag**. The tag marks the source that this version was made from.
4. Leave **Target** at `master`.
5. As the title, write `Synthia 0.9.0`.
6. Paste the text from below into the description, and fill in what is new.
7. Drag the files into the box for binaries under the description. Wait until they are all uploaded.
8. Tick **This is a pre-release** if you want to say that it isn't finished yet.
9. Click **Publish release**.

**When the files are on different computers:** click **Save draft** instead of publishing. On the other computer, open the same page, click the pencil beside the draft, add the next file, and publish when all are there. Nobody else sees a draft.

### Text to paste

```
## Download

- **Windows 10 or 11:** get `Synthia-0.9.0-Windows.zip`, unpack it, and start `Synthia.exe`. If Windows shows a warning, click *More info*, then *Run anyway*.
- **Mac with macOS 11 or newer:** get `Synthia-0.9.0-macOS-Intel.zip`, open it, and drag Synthia into Applications. The first time, macOS refuses to start it. Then open System Settings, Privacy & Security, and click *Open Anyway*.
- **Linux (Ubuntu 22.04, Debian 12, Fedora 36, or newer):** get `Synthia-0.9.0-Linux.tar.gz`, unpack it, and start `synthia` in the folder.
- **Guix:** get the source, and run `start_guix.scm`. The README has more.

## What's new

-
```

The warnings come because the programs have no paid certificate from Microsoft or Apple behind them.

## 6. Try it

Download each file from the release page, best on a computer that never had Synthia. Unpack it, start it, and play a note.

## When something is wrong

- **The text is wrong:** click the pencil beside the release, change it, and click **Update release**.
- **A program is wrong:** fix it and publish a new version, such as 0.9.1. Don't exchange a file that people may have downloaded already, or there will be two different programs with the same number.
- **The whole release was a mistake:** click the trash can beside it. The tag stays; delete it under **Tags** on the same page.
