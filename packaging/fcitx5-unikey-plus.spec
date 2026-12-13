Name:           fcitx5-unikey-plus
Version:        5.1.13
Release:        1%{?dist}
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
UniKey Plus adds Vietnamese typing and a setup assistant to Fcitx 5.
It uses its own input method and settings alongside fcitx5-unikey.

%prep
%autosetup

%build
%cmake -DENABLE_PLUS=ON
%cmake_build

%install
%cmake_install

%check
%cmake_build --target check-unikeyplus-setup
desktop-file-validate %{buildroot}%{_datadir}/applications/unikeyplus-setup.desktop

%files
%license LICENSES/*.txt
%{_bindir}/unikeyplus-setup
%{_libdir}/fcitx5/libunikeyplus.so
%{_datadir}/fcitx5/addon/unikeyplus.conf
%{_datadir}/fcitx5/inputmethod/unikeyplus.conf
%{_datadir}/applications/unikeyplus-setup.desktop

%changelog
* Sun Dec 13 2026 UniKey Plus contributors - 5.1.13-1
- Initial side-by-side Fcitx5 package and Vietnamese setup assistant.
