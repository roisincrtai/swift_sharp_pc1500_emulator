#!/bin/sh
set +x
set -eu
umask 077

usage() {
    cat <<'USAGE'
Usage: distribute.sh [--package-only | NOTARY_PROFILE]

Build and sign the Release app and write a ZIP under build/distribution.
When notarization credentials are configured, submit the app to Apple and
staple the ticket. --package-only skips notarization.

Environment:
  PC1500_DEVELOPER_TEAM_ID       Override the Apple Developer team selected in Xcode
  PC1500_BUILD_NUMBER           Bundle build number (default: 2)
  PC1500_NOTARY_PROFILE          Keychain profile from xcrun notarytool store-credentials
  PC1500_NOTARY_KEY_ID           App Store Connect team API key ID
  PC1500_NOTARY_ISSUER_ID        App Store Connect issuer ID
  PC1500_NOTARY_KEY_PATH         Path to the .p8 key outside the repository
  PC1500_DISTRIBUTION_KEEP_LOGS  Set to 1 to retain private diagnostic logs
USAGE
}

fail() {
    printf '%s\n' "$1" >&2
    exit 1
}

[ "$#" -le 1 ] || { usage >&2; exit 2; }
notary_profile=${PC1500_NOTARY_PROFILE:-}
key_id=${PC1500_NOTARY_KEY_ID:-}
issuer_id=${PC1500_NOTARY_ISSUER_ID:-}
key_path=${PC1500_NOTARY_KEY_PATH:-}
case "${1:-}" in
    -h|--help) usage; exit 0 ;;
    --package-only) notary_profile=; key_id=; issuer_id=; key_path= ;;
    -*) usage >&2; exit 2 ;;
    '') ;;
    *) notary_profile=$1 ;;
esac

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd -P)
build_number=${PC1500_BUILD_NUMBER:-2}
case "$build_number" in
    ''|0*|*[!0-9]*) fail "PC1500_BUILD_NUMBER must be a positive integer." ;;
esac

notarize=no
if [ -n "$notary_profile" ]; then
    notarize=yes
elif [ -n "$key_id$issuer_id$key_path" ]; then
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
    notarize=yes
fi

valid_team() {
    case "$1" in
        *[!A-Z0-9]*) return 1 ;;
        ??????????) return 0 ;;
        *) return 1 ;;
    esac
}

identities=$(/usr/bin/security find-identity -v -p codesigning 2>/dev/null) ||
    fail "Could not read code-signing identities from Keychain."
team=${PC1500_DEVELOPER_TEAM_ID:-}
if [ -z "$team" ]; then
    team=$(/usr/bin/defaults read com.apple.dt.Xcode IDEProvisioningTeamManagerLastSelectedTeamID 2>/dev/null) || team=
    if ! valid_team "$team"; then
        team=$(printf '%s\n' "$identities" |
            /usr/bin/sed -nE '/"Developer ID Application:/s/.* \(([A-Z0-9]{10})\)".*/\1/p' |
            /usr/bin/sort -u)
    fi
fi
valid_team "$team" || fail "Select your Apple Developer team in Xcode or set PC1500_DEVELOPER_TEAM_ID."

identity=$(printf '%s\n' "$identities" | /usr/bin/awk -v team="$team" '
    /"Developer ID Application: / && index($0, " (" team ")\"") { print $2 }
')
case "$identity" in
    '') fail "No Developer ID Application certificate with its private key is available for the selected team." ;;
    *[!0-9A-Fa-f]*) fail "Expected one valid Developer ID Application signing identity for the selected team." ;;
esac

app="$root/build/unsigned/Release/PC1500Emulator.app"
entitlements="$root/src/ui/PC1500Emulator.entitlements"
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

run Build "$root/build.sh"
[ -x "$app/Contents/MacOS/PC1500Emulator" ] ||
    fail "The build did not produce the Release app."
rom_files=$(find "$app/Contents" \( -iname '*.rom' -o -iname '*.bin' -o -iname '*.dump' \) -print)
if [ -e "$app/Contents/Resources/rom" ] || [ -L "$app/Contents/Resources/rom" ] ||
   [ -n "$rom_files" ]; then
    fail "The Release bundle contains ROM resources."
fi

version=$(/usr/bin/plutil -extract CFBundleShortVersionString raw -o - "$app/Contents/Info.plist" 2>/dev/null) ||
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

staged_app="$stage/PC1500Emulator.app"
run Stage /usr/bin/ditto "$app" "$staged_app"
run SetBuildNumber /usr/bin/plutil -replace CFBundleVersion -string "$build_number" "$staged_app/Contents/Info.plist"
run Sign /usr/bin/codesign --force --sign "$identity" --options runtime --timestamp \
    --entitlements "$entitlements" "$staged_app"
run VerifySignature /usr/bin/codesign --verify --deep --strict "$staged_app"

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
