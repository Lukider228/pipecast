# Packages for Arch

| Folder | What it builds | Needs |
|---|---|---|
| `pipecast-git` | Whatever is on `main` right now | Nothing, it can be published as it is |
| `pipecast` | A release | Its tag on GitHub, `v1.0.1` for instance |

## Publishing to the AUR

An account on <https://aur.archlinux.org> with an SSH key in its profile. On
2026-12-26 registration was closed to everybody, with no date for its return; until
then the README tells how to install straight from here.

Then once per package:

```bash
git clone ssh://aur@aur.archlinux.org/pipecast-git.git
cp packaging/aur/pipecast-git/{PKGBUILD,.SRCINFO,pipecast.install} pipecast-git/
cd pipecast-git
git config user.email "169144888+Lukider228@users.noreply.github.com"
git add -A && git commit -m "Pipecast in the AUR" && git push
```

The address in a commit is there for everybody to see, hence the third line.

## A new release

1. The version stands in `CMakeLists.txt`, in `data/io.github.pipecast.metainfo.xml`
   and in `pipecast/PKGBUILD`, there with `sha256sums=('SKIP')`: the sum of an
   archive cannot lie in the archive itself.
2. `git tag v1.0.1 && git push origin v1.0.1`, and a release on GitHub from it:
   that is where the running program looks for updates.
3. In `packaging/aur/pipecast`: `updpkgsums && makepkg --printsrcinfo > .SRCINFO`.

After every change of a `PKGBUILD`, `.SRCINFO` has to be made anew. The recipe on
`main` is what `paru` looks at: until its number is raised there, nobody who
installed it that way hears of the new version.

Those who press "Update" in the program get the archive of the tag, and out of it
`scripts/update.sh`. It is started by the versions people have, so what it is
called with and the words it answers with stay as they are; the tests
`ownScriptKeepsTheBargain` and `packageIsHandedToPacman` see to that.
