# Where the files are, and how to remove DrumPersona by hand

Every file DrumPersona puts on your computer, per system: the plug-in itself, and the
folder with your own work (the drummers and styles you made, the kits you added).
If you want to remove it, back up your work, or move it to another computer, this is
the page.

> **Status.** DrumPersona has no published release yet. This page describes the packages of
> version 1: the folders below are the ones the installers use and the ones your DAW scans.

## Contents

- [The short version](#the-short-version)
- [macOS](#macos)
- [Windows](#windows)
- [Linux](#linux)
- [What is in your data folder](#what-is-in-your-data-folder)
- [Back up, move, or start over](#back-up-move-or-start-over)
- [What your projects keep](#what-your-projects-keep)
- [Your DAW's plug-in list](#your-daws-plug-in-list)
- [Advanced: another data folder](#advanced-another-data-folder)

## The short version

DrumPersona is in **two places**, and nowhere else:

1. **The plug-in files**: one per format (VST3, CLAP, and AU on macOS), in the standard
   plug-in folders of your system.
2. **The data folder**: your own drummers, styles, kits, themes and preferences. One folder.

No registry entry, no hidden file, no background service. The plug-in does not connect to
the internet by itself; it does so only when you press **Check for new kits** or install a kit in the kit library. Opening the library reads only what is on disk.

To remove the plug-in, delete the plug-in files. Your data folder stays, so that your work
is still there if you come back; delete it too for a complete removal.

## macOS

### The plug-in files

Each format goes in the folder for **all users** (needs an administrator) or in the same
folder under **your own** `~/Library` (no administrator needed). Look in both.

| Format | All users | Only you |
|---|---|---|
| VST3 | `/Library/Audio/Plug-Ins/VST3/DrumPersona.vst3` | `~/Library/Audio/Plug-Ins/VST3/DrumPersona.vst3` |
| CLAP | `/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap` | `~/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap` |
| AU | `/Library/Audio/Plug-Ins/Components/DrumPersona.component` | `~/Library/Audio/Plug-Ins/Components/DrumPersona.component` |

`~` is your home folder. In the Finder: **Go > Go to Folder...** (Shift-Command-G), then paste
a path. Hold **Option** while you open the **Go** menu to reach your `Library`.

### Your data folder

```
~/Library/Application Support/DrumPersona/
```

### Choosing the formats

The installer opens on a list of the three formats, VST3, CLAP and Audio Unit, each ticked.
Untick the ones your DAW does not read; only the ticked ones are installed, and the ones
you leave out are not touched if they are already there. Installing again with another
choice adds to what is there. From Terminal, `installer -pkg <the .pkg> -target /
-showChoiceChangesXML` lists the choices (`vst3`, `clap`, `au`), and `-applyChoiceChangesXML
<a plist>` sets them.

### Removing it with the uninstaller

The installer puts an uninstaller beside the plug-ins: open
`/Library/Application Support/DrumPersona/` in the Finder (**Go > Go to Folder...**) and
double-click **Uninstall DrumPersona.command**. It opens Terminal and asks for your password,
removes the three plug-ins (from `/Library` and from your own `~/Library`), forgets the
installer's receipt and removes itself. Your data folder is kept. If macOS refuses to open
it because it is from an unidentified developer, use **Open Anyway** as for the installer
(see below), or run it from Terminal:
`sudo "/Library/Application Support/DrumPersona/Uninstall DrumPersona.command"`.

### Removing it by hand

In the Finder, move the three `DrumPersona` items above to the Trash (from both the
`/Library` and the `~/Library` folders, if they exist). Or in Terminal:

```sh
sudo rm -rf "/Library/Audio/Plug-Ins/VST3/DrumPersona.vst3" \
            "/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap" \
            "/Library/Audio/Plug-Ins/Components/DrumPersona.component"
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/DrumPersona.vst3" \
       "$HOME/Library/Audio/Plug-Ins/CLAP/DrumPersona.clap" \
       "$HOME/Library/Audio/Plug-Ins/Components/DrumPersona.component"
```

Then, only if you want your work gone too:

```sh
rm -rf "$HOME/Library/Application Support/DrumPersona"
```

The installer leaves a receipt, which is harmless. To forget it as well:
`pkgutil --pkgs | grep -i drumpersona`, then `sudo pkgutil --forget <the name it printed>`.

### Opening the installer the first time

The installer is not notarized by Apple (it is a free project with no Apple developer
account). The first time, macOS says it cannot check it. Try to open it, then go to
**System Settings > Privacy & Security**, scroll down, and click **Open Anyway** (this is
Apple's own procedure for software it has not notarized). Check the downloaded file against
`SHA256SUMS.txt` from the same release before you do.

Because of that, the plug-ins carry only an ad-hoc signature. DrumPersona is tested in
REAPER. Logic Pro and GarageBand (Audio Units only) may refuse or hide a plug-in that has no
Apple Developer ID signature, and DrumPersona has not been checked in them; for those hosts
build from source (`docs/BUILD.md`) and sign with your own identity.

## Windows

### The plug-in files

Each format goes in the folder for **all users** (needs an administrator) or in the folder
**for you only**. Look in both.

| Format | All users | Only you |
|---|---|---|
| VST3 (a folder) | `C:\Program Files\Common Files\VST3\DrumPersona.vst3\` | `%LOCALAPPDATA%\Programs\Common\VST3\DrumPersona.vst3\` |
| CLAP (one file) | `C:\Program Files\Common Files\CLAP\DrumPersona.clap` | `%LOCALAPPDATA%\Programs\Common\CLAP\DrumPersona.clap` |

There is no AU on Windows. To open a folder, paste its path in the File Explorer address
bar (`%LOCALAPPDATA%` works there).

### Your data folder

```
%LOCALAPPDATA%\DrumPersona\       usually C:\Users\<you>\AppData\Local\DrumPersona\
```

It is the *local* app data, not the roaming one, so it is not copied at every sign-in on a
network profile (the SoundFonts and kits can be large). `AppData` is hidden: type the path in
the address bar, or turn on **View > Show > Hidden items**.

### Choosing the formats

After the folder (all users or only you), a page lists the two formats, VST3 and CLAP, both
ticked; untick the one your DAW does not read. At least one must stay ticked. A format you
leave out is not touched if it is already there. For a silent install, name the formats on
the command line:

```
DrumPersona-<version>-Windows-x64.exe /S /CurrentUser /FORMATS=clap
```

`/FORMATS=vst3`, `/FORMATS=clap` or `/FORMATS=vst3,clap` (both when it is not given); any other
value stops the installer with an error. `/CurrentUser` or `/AllUsers` chooses the folder.

### Opening the installer the first time

The installer is not signed (it is a free project with no code-signing certificate), so
Windows SmartScreen may say "Windows protected your PC". Click **More info**, then
**Run anyway**. Check the file first: `Get-FileHash <the installer>` must print the value
listed in `SHA256SUMS.txt` from the same release.

### Removing it

With the installer: **Settings > Apps > Installed apps > DrumPersona > Uninstall**. It removes
the plug-ins it installed and asks whether to keep your data folder (it keeps it unless you
say otherwise).

By hand, in PowerShell (adjust the first two lines if you chose "only me"):

```powershell
Remove-Item -Recurse -Force "$env:CommonProgramFiles\VST3\DrumPersona.vst3"
Remove-Item -Force "$env:CommonProgramFiles\CLAP\DrumPersona.clap"
# only if you want your work gone too:
Remove-Item -Recurse -Force "$env:LOCALAPPDATA\DrumPersona"
```

## Linux

### The plug-in files

| Format | System-wide | Only you |
|---|---|---|
| VST3 (a folder) | `/usr/lib/vst3/DrumPersona.vst3/` (or `/usr/local/lib/vst3/`) | `~/.vst3/DrumPersona.vst3/` |
| CLAP (one file) | `/usr/lib/clap/DrumPersona.clap` | `~/.clap/DrumPersona.clap` |

There is no AU on Linux.

### Your data folder

```
$XDG_DATA_HOME/DrumPersona/       usually ~/.local/share/DrumPersona/
```

`XDG_DATA_HOME` is normally not set, which gives `~/.local/share`. A relative value is
ignored, as the XDG Base Directory specification says.

### Removing it

The archive's `install.sh` installs both formats for you only. `./install.sh --formats vst3` (or
`clap`, or `vst3,clap`) installs only the ones you name and leaves the other as it was, and
`--system` (as root) installs for every user. Its `uninstall.sh` removes whichever of the two is
there (`--system` for the system-wide copies). By hand:

```sh
rm -rf ~/.vst3/DrumPersona.vst3 ~/.clap/DrumPersona.clap
sudo rm -rf /usr/lib/vst3/DrumPersona.vst3 /usr/lib/clap/DrumPersona.clap   # a system-wide install
# only if you want your work gone too:
rm -rf "${XDG_DATA_HOME:-$HOME/.local/share}/DrumPersona"
```

## What is in your data folder

Same layout on the three systems.

| Path in the folder | What it holds | Your work? |
|---|---|---|
| `user/personas/` | The drummers you created or edited (a custom drummer, a drummer made **from MIDI**). | Yes |
| `user/styles/` | The styles you created, for example a style made **from a MIDI file** (Import from MIDI…). | Yes |
| `user/kits/` | The kits you saved or imported. | Yes |
| `user/patches/` | The sounds you made or imported for the pads. | Yes |
| `user/soundfonts/` | The `.sf2` files you imported. | Yes |
| `user/bridges/` | The MIDI note maps (bridges) you wrote by hand. | Yes |
| `user/shapes/` | The song shapes you saved from the Song wizard (Save as a shape…). | Yes |
| `user/layouts/` | The output layouts you saved from the Outputs window (Save layout as…). | Yes |
| `shapes.xml` | The Song wizard's starred shapes and the shape you used last. | Yes, a few lines |
| `themes/` | The theme files you wrote. | Yes |
| `names.xml` | The names you gave to drummers (Rename...). | Yes |
| `prefs.xml` | Your preferences: language, theme, middle C, note names. | Yes, a few lines |
| `user/downloads/` | Kit archives downloaded from the catalogue. Can be fetched again. | No |
| `user/catalog/` | The catalogue's index. Fetched again when needed. | No |
| `trash/<date and time>/` | Files DrumPersona set aside instead of deleting (a kit you removed, a file it could not read). Restore one by moving it back. | If you need it |
| `README.md` | A note that points here. | No |

DrumPersona **never empties the trash by itself**. Delete `trash/` whenever you like.

All of these are plain text (XML), except the `.sf2` files and the downloaded kit archives.
You can open them in any text editor.

## Back up, move, or start over

- **Back up**: copy the whole data folder. It is your work, complete.
- **Move to another computer**: install DrumPersona there, close the DAW, and copy the folder
  into the same place (the table above gives it for that system). A file made on one
  system works on the others.
- **Start over**: close the DAW, move the data folder aside (do not delete it right away),
  and open DrumPersona. It creates a fresh one.
- **Update**: installing a new version never touches the data folder.

## What your projects keep

A DAW project that uses DrumPersona stores the plug-in's state **inside the project file**:
the style, drummer and kit it uses, the song's parts, the mixer, the retouches to the kit.

- Removing the plug-in does not change your projects. The DAW shows the plug-in as missing.
- A project that uses a drummer, style or kit **you made** needs that file in your data
  folder. If it is missing, DrumPersona says so and another one plays until you bring the
  file back. Drummers and kits that come with DrumPersona are inside the plug-in.

## Your DAW's plug-in list

Most DAWs keep a list of the plug-ins they found, and show a removed plug-in until they scan
again.

- **REAPER**: Options > Preferences > Plug-ins > VST (or CLAP) > **Re-scan**; **Clear cache and
  re-scan** if it still shows.
- **Logic Pro** (AU): the **Plug-in Manager** re-checks the Audio Units.
- **Other DAWs**: look for a plug-in manager or a "rescan" in the preferences.

## Advanced: another data folder

If the environment variable `DP_DATA_DIR` is set when the DAW starts, DrumPersona uses that
folder instead. Use it to keep several libraries, or to keep your work on another drive.
The tests of the project use it too, so that they never touch your own files.
