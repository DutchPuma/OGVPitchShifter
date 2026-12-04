#!/usr/bin/env bash
# Maakt een Mac-installer (.pkg) voor OGV Pitch Shifter met keuze uit VST3, AU en de Standalone-app.
#
# Gebruik (vanuit de projectmap):
#   ./installer/mac/make_installer.sh
#
# Optioneel, als je een Apple Developer-account hebt (zonder werkt het ook,
# maar dan krijgen anderen een "onbekende ontwikkelaar"-melding):
#   DEV_ID_APP="Developer ID Application: Jouw Naam (TEAMID)"
#   DEV_ID_INSTALLER="Developer ID Installer: Jouw Naam (TEAMID)"
#   NOTARY_PROFILE="naam-van-je-notarytool-profiel"
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

NAME="OGV Pitch Shifter"
BUNDLE_ID="com.ogv.ogvpitchshifter"
VERSION="$(sed -n 's/^project(OGVPitchShifter VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
[ -n "$VERSION" ] || { echo "Geen versie gevonden in CMakeLists.txt" >&2; exit 1; }
# Zelfde bouwmap als build.sh (buiten een pad met een ' erin)
BUILD_DIR="build"
case "$PWD" in
  *"'"*) BUILD_DIR="$HOME/Library/Caches/OGVPitchShifter-build" ;;
esac
ART="$BUILD_DIR/OGVPitchShifter_artefacts/Release"
WORK="$BUILD_DIR/installer"
OUT="dist/OGVPitchShifter-${VERSION}-mac.pkg"

# 1) Altijd een release-build (Apple Silicon + Intel), zodat hij op elke Mac werkt
echo "==> Release-build maken voor de installer"
./build.sh --release

rm -rf "$WORK"
mkdir -p "$WORK/vst3" "$WORK/au" "$WORK/app" "$WORK/pkgs" "$WORK/scripts" dist

cp -R "$ART/VST3/$NAME.vst3"       "$WORK/vst3/"
cp -R "$ART/AU/$NAME.component"    "$WORK/au/"
cp -R "$ART/Standalone/$NAME.app"  "$WORK/app/"

# 2) Ondertekenen (ad-hoc als je geen Developer ID hebt)
# De Standalone-app mag audio-input (microfoon) gebruiken
cat > "$WORK/entitlements.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>com.apple.security.device.audio-input</key>
    <true/>
</dict>
</plist>
PLIST

sign() {
  if [ -n "${DEV_ID_APP:-}" ]; then
    codesign --force --deep --timestamp --options runtime \
             --entitlements "$WORK/entitlements.plist" --sign "$DEV_ID_APP" "$1"
  else
    codesign --force --deep --sign - "$1"
  fi
}
echo "==> Ondertekenen"
sign "$WORK/vst3/$NAME.vst3"
sign "$WORK/au/$NAME.component"
sign "$WORK/app/$NAME.app"

# 3) Na installatie van de AU: macOS laten herscannen
cat > "$WORK/scripts/postinstall" <<'EOF'
#!/bin/bash
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
exit 0
EOF
chmod +x "$WORK/scripts/postinstall"

# 4) Losse pakketjes per onderdeel
make_component_pkg() { # $1=bron  $2=installatiemap  $3=id-achtervoegsel  $4=extra args
  local plist="$WORK/$3.plist"
  pkgbuild --analyze --root "$1" "$plist" >/dev/null
  # Niet "verhuizen" naar een andere kopie op de schijf, altijd in de vaste map installeren
  local i=0
  while /usr/libexec/PlistBuddy -c "Print :$i" "$plist" >/dev/null 2>&1; do
    # pkgbuild laat deze sleutel soms weg; dan moet hij toegevoegd worden
    /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$plist" 2>/dev/null \
      || /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$plist"
    i=$((i + 1))
  done
  pkgbuild --root "$1" \
           --component-plist "$plist" \
           --install-location "$2" \
           --identifier "$BUNDLE_ID.$3" \
           --version "$VERSION" \
           ${4:-} \
           "$WORK/pkgs/$3.pkg"
}

echo "==> Pakketten maken"
make_component_pkg "$WORK/vst3" "/Library/Audio/Plug-Ins/VST3"       vst3
make_component_pkg "$WORK/au"   "/Library/Audio/Plug-Ins/Components" au "--scripts $WORK/scripts"
make_component_pkg "$WORK/app"  "/Applications"                      app

# 5) Eén installer met keuzemenu
cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$NAME $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <os-version min="11.0"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="au"/>
        <line choice="app"/>
    </choices-outline>
    <choice id="vst3" title="VST3 plugin" description="Voor FL Studio, Ableton, Cubase, Reaper en andere DAW's.">
        <pkg-ref id="$BUNDLE_ID.vst3"/>
    </choice>
    <choice id="au" title="Audio Unit (AU)" description="Voor Logic Pro en GarageBand.">
        <pkg-ref id="$BUNDLE_ID.au"/>
    </choice>
    <choice id="app" title="Standalone app" description="OGV Pitch Shifter als losse app in je Programma's-map (met microfoon).">
        <pkg-ref id="$BUNDLE_ID.app"/>
    </choice>
    <pkg-ref id="$BUNDLE_ID.vst3" version="$VERSION">vst3.pkg</pkg-ref>
    <pkg-ref id="$BUNDLE_ID.au" version="$VERSION">au.pkg</pkg-ref>
    <pkg-ref id="$BUNDLE_ID.app" version="$VERSION">app.pkg</pkg-ref>
</installer-gui-script>
EOF

echo "==> Installer samenstellen"
UNSIGNED="$WORK/OGVPitchShifter-unsigned.pkg"
productbuild --distribution "$WORK/distribution.xml" \
             --package-path "$WORK/pkgs" \
             --resources "installer/mac/resources" \
             "$UNSIGNED"

if [ -n "${DEV_ID_INSTALLER:-}" ]; then
  productsign --sign "$DEV_ID_INSTALLER" "$UNSIGNED" "$OUT"
else
  cp "$UNSIGNED" "$OUT"
fi

# 6) Optioneel: notariseren bij Apple (dan geen waarschuwing bij anderen)
if [ -n "${NOTARY_PROFILE:-}" ] && [ -n "${DEV_ID_INSTALLER:-}" ]; then
  echo "==> Notariseren (kan een paar minuten duren)"
  xcrun notarytool submit "$OUT" --keychain-profile "$NOTARY_PROFILE" --wait
  xcrun stapler staple "$OUT"
fi

echo ""
echo "Klaar! Installer: $ROOT/$OUT"
if [ -z "${DEV_ID_INSTALLER:-}" ]; then
  echo "Let op: niet ondertekend met een Developer ID. Anderen openen hem met"
  echo "rechtermuisklik > Open (of via Systeeminstellingen > Privacy en beveiliging > Toch openen)."
fi
