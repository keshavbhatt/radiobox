# Licensing

Radiobox is open source. The program is GPL-3.0-or-later; the licensing module has a licence of
its own; a few parts that come from elsewhere keep theirs.

## The program: GPL-3.0-or-later

Everything in this repository except the licensing module (next section) and the parts listed
under "Other parts" is licensed under the GNU General Public License, version 3 or, at your
option, any later version. The text is in `LICENSE` and `LICENSES/GPL-3.0-or-later.txt`. You may
use, study, change and share it under the GPL's terms: derived works stay under the GPL and come
with their source.

### Additional permission under GNU GPL version 3 section 7

If you modify this program, or any covered work, by combining it with the Ktechpit Licensing
Module (the files listed below), the licensors of this program grant you additional permission
to convey the resulting work, provided the Module is unmodified and the resulting work is an
official build published by Ktechpit. A work under the GPL that is built or conveyed by anyone
else must not contain the Module.

## The licensing module: Ktechpit Licensing Module License

The account, licence and evaluation-period code is not part of the GPL-licensed work. It is
source-available under the Ktechpit Licensing Module License
(`LICENSES/LicenseRef-Ktechpit-Licensing-Module.txt`): you may read it and build it unmodified
for your own use, and you may not modify it, bypass it, redistribute it or use its endpoints in
other software. These paths (reserved; the module arrives with a later version):

- `src/modules/AccountAndLicense/`
- `src/core/licensing/`
- `src/services/licensing/`

`REUSE.toml` records the same mapping in machine-readable form.

## Other parts

- ktechpit-style (`libs/ktechpit-style`) and KtechpitApps (`libs/ktechpit-apps`): MIT.
- Lucide icons (`libs/ktechpit-style/resources/icons`, `src/ui/resources/glyphs`) and the mpv
  client headers (`libs/mpv`): ISC.
- The AppStream metainfo: CC0-1.0.

`THIRD_PARTY.md` lists what the packages carry and under which licence.

## What this means for forks and contributors

- Contributions to the GPL part are welcome under the GPL.
- A fork that ships its own builds must leave the module out and replace what it provides, and
  must not talk to Ktechpit's licence servers.
- Official builds (the snap, the Flatpak and other packages published by Ktechpit) combine both
  parts under the additional permission above.
