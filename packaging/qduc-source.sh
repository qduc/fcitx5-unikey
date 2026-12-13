# Shared by the RPM and Arch builders. Archive only the fork’s build inputs,
# including local source changes, without depending on a published Git tag.
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
version=$(sed -n 's/^project(fcitx5-unikey VERSION \([0-9.]*\)).*/\1/p' "$root/CMakeLists.txt")
: "${version:?Missing CMake project version}"
name=fcitx5-unikey-qduc
archive="$name-$version.tar.gz"

qduc_source() {
    (cd "$root" && tar --transform "s,^,$name-$version/," -czf "$1/$archive" \
        CMakeLists.txt LICENSES \
        {core,src,setup,unikey,vni}/CMakeLists.txt \
        {core,src,setup,unikey,vni}/*.{cpp,h} src/*.in setup/unikey-qduc-setup.desktop)
}
