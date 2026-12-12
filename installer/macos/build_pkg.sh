#!/bin/bash
# =============================================================================
#  Visualhzr - macOS installer (.pkg) with a choice of formats
#
#    installer/macos/build_pkg.sh <artefacts dir> <version> <output.pkg>
#
#  <artefacts dir> has AU/ VST3/ Standalone/ (JUCE build output, already signed).
#  Unsigned .pkg: fine for testing (right-click > Open the first time).  For
#  distribution sign it with a "Developer ID Installer" certificate
#  (productsign) and notarize it.
# =============================================================================
set -euo pipefail
ART="$1"; VERSION="$2"; OUT="$3"
WORK="$(mktemp -d)"
ID=com.visualhzr.visualhzr

component() {   # name, source bundle, install location
    local name="$1" src="$2" dest="$3"
    [ -e "$src" ] || return 0
    mkdir -p "$WORK/root-$name"
    cp -R "$src" "$WORK/root-$name/"
    # keep bundles where we put them (no relocation to another copy found on disk)
    pkgbuild --analyze --root "$WORK/root-$name" "$WORK/$name.plist"
    plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/$name.plist" 2>/dev/null || true
    pkgbuild --root "$WORK/root-$name" --component-plist "$WORK/$name.plist" \
             --identifier "$ID.$name" --version "$VERSION" --install-location "$dest" \
             "$WORK/$name.pkg"
    CHOICES="$CHOICES $name"
}

CHOICES=""
component vst3       "$ART/VST3/Visualhzr.vst3"      "/Library/Audio/Plug-Ins/VST3"
component au         "$ART/AU/Visualhzr.component"   "/Library/Audio/Plug-Ins/Components"
component standalone "$ART/Standalone/Visualhzr.app" "/Applications"

title() {
    case "$1" in
        vst3)       echo "VST3 plugin (Ableton Live, Cubase, Studio One, Reaper, Bitwig, FL Studio...)";;
        au)         echo "Audio Unit (Logic Pro, GarageBand, MainStage)";;
        standalone) echo "Standalone app (no DAW needed)";;
    esac
}

{
    echo '<?xml version="1.0" encoding="utf-8"?>'
    echo '<installer-gui-script minSpecVersion="2">'
    echo "  <title>Visualhzr $VERSION</title>"
    echo '  <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64"/>'
    echo '  <domains enable_localSystem="true"/>'
    echo '  <choices-outline>'
    for c in $CHOICES; do echo "    <line choice=\"$c\"/>"; done
    echo '  </choices-outline>'
    for c in $CHOICES; do
        echo "  <choice id=\"$c\" title=\"$(title $c)\" start_selected=\"true\">"
        echo "    <pkg-ref id=\"$ID.$c\"/>"
        echo '  </choice>'
        echo "  <pkg-ref id=\"$ID.$c\" version=\"$VERSION\" onConclusion=\"none\">$c.pkg</pkg-ref>"
    done
    echo '</installer-gui-script>'
} > "$WORK/distribution.xml"

productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" "$OUT"
rm -rf "$WORK"
echo "built $OUT"
