# Licence texts for Homebrew kegs that carry none

`package_macos.sh` copies `<formula>/COPYING` into the Apple silicon download when the formula's keg
holds no licence text, and only while `brew info` states the licence in `<formula>/license_expression`.

- `glib/COPYING`: GLib's own LGPL-2.1-or-later text, byte-identical to
  https://github.com/GNOME/glib/blob/2.90.2/LICENSES/LGPL-2.1-or-later.txt (git blob `c9aa53018e76`)
