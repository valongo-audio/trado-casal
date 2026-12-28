Valongo Audio for Linux x86_64 - BETA
Trado, Casal and Reza (VST3), the Pazo helpers and Pazo.

This is a beta build. It is compiled and checked automatically, and has been tried with REAPER on Ubuntu under WSL2,
not yet on a native Linux system. Expect problems, and please report them:
https://github.com/valongo-audio/trado-casal/issues

INSTALL
  tar -xzf Trado-Casal-Linux-x86_64-*.tar.gz
  cd Trado-Casal-Linux-x86_64-*/
  ./install-linux.sh                    (sets up Pazo too; answer n to skip it)
  ./install-linux.sh --without-pazo

No sudo: everything goes into your home folder.
  Plug-ins:          ~/.vst3
  Helpers, factory:  ~/.local/share/Valongo Audio   ($XDG_DATA_HOME if you set it)
Then rescan the plug-ins in your DAW.

NEEDS
  A 64-bit Intel or AMD system with glibc 2.35 or later (Ubuntu 22.04 or newer and similar), and a DAW that
  loads VST3. On Debian or Ubuntu, if a plug-in does not load:
    sudo apt install libasound2 libfreetype6 libfontconfig1 libx11-6 libxext6 libxrandr2 libxinerama1 libxcursor1

PAZO
  Included. Setting it up needs an internet connection the first time. To do it later:
    bash "$HOME/.local/share/Valongo Audio/pazo/install-pazo.sh"
  Offline audio validation in Pazo is macOS only.

UNINSTALL
  bash "$HOME/.local/share/Valongo Audio/uninstall-linux.sh"
Your songs, styles, kits, voices, presets and settings stay.
