Name:           lynxion
Version:        0.1.0
Release:        1%{?dist}
Summary:        Nebulynx Lynxion Privacy WebKit Browser
License:        Proprietary
URL:            https://nebulynx.example.com/lynxion

BuildRequires:  cmake, gcc-c++, gtk3-devel, webkit2gtk4.1-devel
Requires:       gtk3, webkit2gtk4.1

%description
Nebulynx Lynxion v0.1.0 Alpha — WebKit privacy browser
packaged with normal app icon (assets/icon.png).

%build
cmake -S %{_sourcedir} -B %{_builddir}/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build %{_builddir}/build -j$(nproc)

%install
DESTDIR=%{buildroot} cmake --install %{_builddir}/build

%files
/usr/bin/lynxion
/usr/share/icons/hicolor/256x256/apps/lynxion.png
/usr/share/applications/lynxion.desktop
