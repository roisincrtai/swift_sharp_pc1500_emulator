#!/bin/sh
set +x
set -eu
umask 077

usage() {
    cat <<'USAGE'
Usage: distribute.sh [--method direct] [--package-only | NOTARY_PROFILE]

Archive and export the Release app with Xcode automatic Developer ID signing,
then write a ZIP under build/distribution. Sign in to Xcode with your team first.
When notarization credentials are configured, submit the app to Apple and
staple the ticket. --package-only skips notarization.

Environment:
  PC1500_DEVELOPER_TEAM_ID      Override the Apple Developer team selected in Xcode
  PC1500_BUNDLE_IDENTIFIER      Use a bundle identifier registered to your team
  PC1500_BUILD_NUMBER           Bundle build number (default: 2)
  PC1500_NOTARY_PROFILE         Keychain profile from xcrun notarytool store-credentials
  PC1500_NOTARY_KEY_ID          App Store Connect team API key ID
  PC1500_NOTARY_ISSUER_ID       App Store Connect issuer ID
  PC1500_NOTARY_KEY_PATH        Path to the .p8 key outside the repository
  PC1500_DISTRIBUTION_KEEP_LOGS  Set to 1 to retain private diagnostic logs
USAGE
}

fail() {
    printf '%s\n' "$1" >&2
    exit 1
}

if [ "${1:-}" = --method ]; then
    [ "${2:-}" = direct ] || { usage >&2; exit 2; }
    shift 2
fi
[ "$#" -le 1 ] || { usage >&2; exit 2; }
package_only=no
notary_profile=${PC1500_NOTARY_PROFILE:-}
key_id=${PC1500_NOTARY_KEY_ID:-}
issuer_id=${PC1500_NOTARY_ISSUER_ID:-}
key_path=${PC1500_NOTARY_KEY_PATH:-}
case "${1:-}" in
    -h|--help) usage; exit 0 ;;
    --package-only) package_only=yes ;;
    -*) usage >&2; exit 2 ;;
    '') ;;
    *) notary_profile=$1 ;;
esac

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd -P)
build_number=${PC1500_BUILD_NUMBER:-2}
bundle_id=${PC1500_BUNDLE_IDENTIFIER:-com.example.pc1500emulator}
case "$build_number" in
    ''|0*|*[!0-9]*) fail "PC1500_BUILD_NUMBER must be a positive integer." ;;
esac
case "$bundle_id" in
    *[!A-Za-z0-9.-]*) fail "PC1500_BUNDLE_IDENTIFIER contains invalid characters." ;;
esac

if [ -n "$key_id" ] && [ -n "$issuer_id" ] && [ -n "$key_path" ]; then
    case "$key_id" in
        ''|*[!A-Z0-9]*) fail "Set a valid PC1500_NOTARY_KEY_ID." ;;
    esac
    if ! printf '%s\n' "$issuer_id" | /usr/bin/grep -Eq '^[0-9a-fA-F]{8}(-[0-9a-fA-F]{4}){3}-[0-9a-fA-F]{12}$'; then
        fail "Set a valid PC1500_NOTARY_ISSUER_ID."
    fi
    [ -f "$key_path" ] && [ -r "$key_path" ] ||
        fail "Set PC1500_NOTARY_KEY_PATH to a readable private key file."
    key_path=$(/usr/bin/readlink -f -- "$key_path" 2>/dev/null) ||
        fail "Could not resolve the notarization private key path."
    case "$key_path" in
        "$root"/*) fail "Keep the notarization private key outside the repository." ;;
    esac
elif [ "$package_only" = no ] && [ -z "$notary_profile" ] && [ -n "$key_id$issuer_id$key_path" ]; then
    fail "Set all three PC1500_NOTARY_KEY_ID, PC1500_NOTARY_ISSUER_ID, and PC1500_NOTARY_KEY_PATH values."
else
    key_path=
fi
notarize=no
if [ "$package_only" = no ] && [ -n "$notary_profile$key_path" ]; then
    notarize=yes
fi

valid_team() {
    case "$1" in
        *[!A-Z0-9]*) return 1 ;;
        ??????????) return 0 ;;
        *) return 1 ;;
    esac
}

team=${PC1500_DEVELOPER_TEAM_ID:-}
if [ -z "$team" ]; then
    team=$(/usr/bin/defaults read com.apple.dt.Xcode IDEProvisioningTeamManagerLastSelectedTeamID 2>/dev/null) || team=
    if ! valid_team "$team"; then
        team=$(/usr/bin/security find-identity -v -p codesigning 2>/dev/null |
            /usr/bin/sed -nE '/"(Developer ID Application|Apple Distribution):/s/.* \(([A-Z0-9]{10})\)".*/\1/p' |
            /usr/bin/sort -u)
    fi
fi
valid_team "$team" || fail "Select your Apple Developer team in Xcode or set PC1500_DEVELOPER_TEAM_ID."

output_dir="$root/build/distribution"
mkdir -p "$output_dir"
work=$(mktemp -d "$output_dir/.distribute.XXXXXX")
logs="$work/logs"
stage="$work/staging"

cleanup() {
    if [ "${PC1500_DISTRIBUTION_KEEP_LOGS:-}" = 1 ]; then
        rm -rf "$stage"
        printf 'Private diagnostic logs: %s\n' "$logs" >&2
    else
        rm -rf "$work"
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
mkdir "$logs" "$stage"

phase_failed() {
    fail "$1 failed. Set PC1500_DISTRIBUTION_KEEP_LOGS=1 to retain private diagnostics."
}

run() {
    phase=$1
    shift
    printf '%s\n' "$phase"
    "$@" > "$logs/$phase.log" 2>&1 || phase_failed "$phase"
}

verify_resources() {
    [ -x "$1/Contents/MacOS/PC1500Emulator" ] ||
        fail "Xcode did not produce the PC1500Emulator application."
    rom_files=$(find "$1/Contents" \( -iname '*.rom' -o -iname '*.bin' -o -iname '*.dump' \) -print)
    if [ -e "$1/Contents/Resources/rom" ] || [ -L "$1/Contents/Resources/rom" ] ||
       [ -n "$rom_files" ]; then
        fail "The distribution bundle contains ROM resources."
    fi
}

set -- -allowProvisioningUpdates
if [ -n "$key_path" ]; then
    set -- "$@" -authenticationKeyPath "$key_path" -authenticationKeyID "$key_id" \
        -authenticationKeyIssuerID "$issuer_id"
fi

project="$stage/project/PC1500Emulator.xcodeproj"
archive="$stage/PC1500Emulator.xcarchive"
run Configure cmake -S "$root" --preset macos -B "$stage/project" \
    -DCMAKE_XCODE_GENERATE_SCHEME=ON -DPC1500_DISTRIBUTION=ON \
    "-DPC1500_BUILD_NUMBER=$build_number" "-DPC1500_BUNDLE_IDENTIFIER=$bundle_id"
run Archive /usr/bin/xcodebuild -project "$project" -scheme PC1500Emulator -configuration Release \
    -destination 'generic/platform=macOS' -derivedDataPath "$stage/DerivedData" \
    -archivePath "$archive" "$@" "DEVELOPMENT_TEAM=$team" archive

archived_app="$archive/Products/Applications/PC1500Emulator.app"
verify_resources "$archived_app"
run VerifyArchive /usr/bin/codesign --verify --deep --strict "$archived_app"

info="$archived_app/Contents/Info.plist"
version=$(/usr/bin/plutil -extract CFBundleShortVersionString raw -o - "$info" 2>/dev/null) ||
    fail "Could not read the Release app version."
case "$version" in
    ''|*[!A-Za-z0-9._-]*) fail "Invalid app version for the distribution filename." ;;
esac
suffix=-unnotarized
[ "$notarize" = no ] || suffix=
name="PC1500Emulator-$version-$build_number-macos$suffix.zip"
output="$output_dir/$name"
if [ -e "$output" ] || [ -L "$output" ]; then
    fail "Distribution archive already exists: $name"
fi

export_options="$stage/ExportOptions.plist"
/usr/bin/plutil -create xml1 "$export_options"
/usr/bin/plutil -insert method -string developer-id "$export_options"
/usr/bin/plutil -insert destination -string export "$export_options"
/usr/bin/plutil -insert signingStyle -string automatic "$export_options"
/usr/bin/plutil -insert teamID -string "$team" "$export_options"
run Export /usr/bin/xcodebuild -exportArchive -archivePath "$archive" -exportPath "$stage/export" \
    -exportOptionsPlist "$export_options" "$@"

staged_app="$stage/export/PC1500Emulator.app"
verify_resources "$staged_app"
run VerifySignature /usr/bin/codesign --verify --deep --strict "$staged_app"
signature=$(/usr/bin/codesign --display --verbose=2 "$staged_app" 2>&1) ||
    fail "Could not inspect the exported signature."
printf '%s\n' "$signature" | /usr/bin/grep -q '^Authority=Developer ID Application:' ||
    fail "Xcode did not export a Developer ID Application signature."
printf '%s\n' "$signature" | /usr/bin/grep -Fxq "TeamIdentifier=$team" ||
    fail "The exported signature belongs to a different Apple Developer team."
printf '%s\n' "$signature" | /usr/bin/grep -Eq 'flags=[^[:space:]]*\([^)]*runtime' ||
    fail "The exported signature is missing Hardened Runtime."
sandbox=$(/usr/bin/codesign -d --entitlements - --xml "$staged_app" 2>/dev/null |
    /usr/bin/plutil -extract 'com\.apple\.security\.app-sandbox' raw -o - - 2>/dev/null) ||
    fail "Could not verify the exported App Sandbox entitlement."
[ "$sandbox" = true ] || fail "The exported app is missing its App Sandbox entitlement."
exported_build=$(/usr/bin/plutil -extract CFBundleVersion raw -o - \
    "$staged_app/Contents/Info.plist" 2>/dev/null) || fail "Could not read the exported build number."
[ "$exported_build" = "$build_number" ] || fail "The exported app has an unexpected build number."

notary() {
    if [ -n "$notary_profile" ]; then
        /usr/bin/xcrun notarytool "$@" --keychain-profile "$notary_profile"
    else
        /usr/bin/xcrun notarytool "$@" --key "$key_path" --key-id "$key_id" --issuer "$issuer_id"
    fi
}

if [ "$notarize" = yes ]; then
    submission="$stage/submission.zip"
    response="$logs/Notarization.json"
    run PrepareSubmission /usr/bin/ditto -c -k --keepParent "$staged_app" "$submission"
    printf '%s\n' "Submitting $name for Apple notarization"
    if ! notary submit "$submission" --wait --output-format json > "$response" 2> "$logs/Notarize.log" ||
       [ "$(/usr/bin/plutil -extract status raw -o - "$response" 2>/dev/null)" != Accepted ]; then
        submission_id=$(/usr/bin/plutil -extract id raw -o - "$response" 2>/dev/null || true)
        if [ -n "$submission_id" ]; then
            notary log "$submission_id" > "$logs/NotaryReport.json" 2>> "$logs/Notarize.log" || true
        fi
        phase_failed Notarization
    fi
    run Staple /usr/bin/xcrun stapler staple "$staged_app"
    run VerifyTicket /usr/bin/xcrun stapler validate "$staged_app"
    run VerifyStapledSignature /usr/bin/codesign --verify --deep --strict "$staged_app"
fi

run Package /usr/bin/ditto -c -k --keepParent "$staged_app" "$stage/$name"
# Publish the completed archive atomically without replacing an existing release.
ln "$stage/$name" "$output" || fail "Could not save archive: $name"
printf 'Created build/distribution/%s\n' "$name"
