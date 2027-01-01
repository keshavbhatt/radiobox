
## Install or update

### Linux: Snap Store

[![Get it from the Snap Store](https://snapcraft.io/static/images/badges/en/snap-store-black.svg)](https://snapcraft.io/radiobox)

```sh
sudo snap install radiobox      # install
sudo snap refresh radiobox      # update now (snaps also update by themselves)
```

### Windows: Microsoft Store

[Get Radiobox from the Microsoft Store](https://apps.microsoft.com/detail/9PLWPS67JLSN). Updates arrive through the Store.

### Linux: AppImage

Download `radiobox-${VERSION}-x86_64.AppImage` below, then:

```sh
chmod +x radiobox-${VERSION}-x86_64.AppImage
./radiobox-${VERSION}-x86_64.AppImage
```

It needs nothing installed and runs on x86_64 distributions from 2022 on. To update, download
the file of the new release and delete the old one; your settings and favourites stay.
`sha256sum -c radiobox-${VERSION}-x86_64.AppImage.sha256` checks the download.
