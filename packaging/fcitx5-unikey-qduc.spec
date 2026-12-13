Name:           fcitx5-unikey-qduc
Version:        5.1.13
Release:        1.qduc%{?dist}
Summary:        Vietnamese input for Fcitx 5 with a setup assistant
License:        GPL-2.0-or-later AND LGPL-2.0-or-later
URL:            https://github.com/qduc/fcitx5-unikey
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  cmake
BuildRequires:  make
BuildRequires:  ninja-build
BuildRequires:  extra-cmake-modules
BuildRequires:  pkgconf-pkg-config
BuildRequires:  gettext
BuildRequires:  fcitx5-devel >= 5.1.13
BuildRequires:  qt6-qtbase-devel
BuildRequires:  desktop-file-utils
Requires:       fcitx5 >= 5.1.13
Requires:       fcitx5-qt6
Recommends:     fcitx5-configtool
Recommends:     fcitx5-gtk3
Recommends:     fcitx5-gtk4

%description
UniKey (qduc) adds Vietnamese typing and a setup assistant to Fcitx 5.
It uses its own input method and settings alongside fcitx5-unikey.

%prep
%autosetup

%build
%cmake -DENABLE_QDUC=ON
%cmake_build

%install
%cmake_install

%check
%cmake_build --target check-unikey-qduc-setup
desktop-file-validate %{buildroot}%{_datadir}/applications/unikey-qduc-setup.desktop

%files
%license LICENSES/*.txt
%{_bindir}/unikey-qduc-setup
%{_libdir}/fcitx5/libunikey-qduc.so
%{_datadir}/fcitx5/addon/unikey-qduc.conf
%{_datadir}/fcitx5/inputmethod/unikey-qduc.conf
%{_datadir}/applications/unikey-qduc-setup.desktop

%changelog
* Sun Dec 13 2026 UniKey (qduc) contributors - 5.1.13-1.qduc
- Initial side-by-side Fcitx5 package and Vietnamese setup assistant.
