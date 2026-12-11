#!/bin/sh
# Archive an unsigned iVM app and zip it as an IPA.
# A device will not accept this signature. Sideloadly, AltStore, or SideStore
# re-signs it with an Apple ID before install.
set -eu
cd "$(dirname "$0")/.."

rm -rf build/Linarium.xcarchive build/ipa build/iVM.ipa
mkdir -p build

xcodebuild \
    -project Linarium.xcodeproj \
    -scheme iVM \
    -configuration Release \
    -destination 'generic/platform=iOS' \
    -archivePath "$PWD/build/Linarium.xcarchive" \
    CODE_SIGNING_ALLOWED=NO \
    CODE_SIGNING_REQUIRED=NO \
    CODE_SIGN_IDENTITY="" \
    DEVELOPMENT_TEAM="" \
    archive

APP=""
for candidate in build/Linarium.xcarchive/Products/Applications/*.app; do
    APP=$candidate
    break
done
if [ -z "$APP" ] || [ ! -d "$APP" ]; then
    echo "archive did not contain an app" >&2
    exit 1
fi

mkdir -p build/ipa/Payload
cp -R "$APP" build/ipa/Payload/
# Ad-hoc signature so the bundle is complete. The installer replaces it.
if command -v codesign >/dev/null 2>&1; then
    codesign --force --sign - --timestamp=none "build/ipa/Payload/$(basename "$APP")" || echo "ad-hoc signature was not applied"
fi
(
    cd build/ipa
    zip -r -y ../iVM.ipa Payload
)
echo "wrote build/iVM.ipa"
