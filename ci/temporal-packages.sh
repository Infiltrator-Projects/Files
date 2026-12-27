#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Independently qualify release-owned temporal providers without Python.
set -euo pipefail
root=$(CDPATH='' cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
catalogue="$root/temporal-providers.json"
command=${1:-}; destination=${2:-}
if [[ -z "$destination" || ( "$command" != fetch && "$command" != verify && "$command" != install ) ]]; then
    echo 'usage: temporal-packages.sh fetch|verify|install DIRECTORY [--select kind:id]...' >&2
    exit 2
fi
shift 2
declare -a requested=()
while (($#)); do
    [[ "$1" == --select && $# -ge 2 ]] || { echo 'Invalid selection arguments' >&2; exit 2; }
    requested+=("$2")
    shift 2
done
for binary in "${CXX:-c++}" curl sha256sum dpkg-deb dpkg; do
    command -v "$binary" >/dev/null || { echo "Missing build tool: $binary" >&2; exit 1; }
done
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"${CXX:-c++}" -std=c++17 "$root/provider_records.cpp" -o "$work/check"
declare -a packages=()

auth=()
token=${GITHUB_TOKEN:-${GH_TOKEN:-}}
[[ -z "$token" ]] || auth=(-H "Authorization: Bearer $token")
request() {
    curl --fail --location --silent --show-error --retry 4 --retry-delay 1 \
         --retry-all-errors --max-time 120 -H 'User-Agent: Infiltrator-native-provider-test' \
         "$@"
}
verify() {
    local records="$destination/providers.json" package file version checksum size field value actual
    [[ -s "$records" && ! -L "$records" ]] || { echo 'No independent provider snapshot' >&2; return 1; }
    "$work/check" verify "$catalogue" "$records" > "$work/records"
    while IFS=$'\t' read -r package version file checksum size; do
        packages+=("$file")
        [[ -f "$destination/$file" && ! -L "$destination/$file" ]] ||
            { echo "Missing package: $file" >&2; return 1; }
        [[ "$(stat -c '%s' -- "$destination/$file")" == "$size" ]] ||
            { echo "Package size mismatch: $file" >&2; return 1; }
        printf '%s  %s\n' "$checksum" "$destination/$file" | sha256sum --check --status ||
            { echo "Package checksum mismatch: $file" >&2; return 1; }
        for field in Package Version Architecture; do
            case "$field" in Package) value="$package";; Version) value="$version";; Architecture) value=amd64;; esac
            actual=$(dpkg-deb -f "$destination/$file" "$field")
            [[ "$actual" == "$value" ]] ||
                { echo "Package $field mismatch: $file" >&2; return 1; }
        done
    done < "$work/records"
    local recorded
    recorded=$(printf '%s\n' "${packages[@]}" | LC_ALL=C sort)
    actual=$(find "$destination" -maxdepth 1 -type f -name '*.deb' -printf '%f\n' | LC_ALL=C sort)
    [[ "$recorded" == "$actual" ]] ||
        { echo 'Unexpected Debian package in snapshot' >&2; return 1; }
}
fetch_one() {
    local repository package minimum_version version deb url metadata bytes file digest
    local ordinal=$2 temp=$3
    IFS=$'\t' read -r repository package minimum_version <<< "$1"
    local release
    release=$(request -H 'Accept: application/vnd.github+json' "${auth[@]}" \
        "https://api.github.com/repos/Infiltrator-Projects/$repository/releases/latest") ||
        { echo "Cannot retrieve release: $repository" >&2; return 1; }
    metadata=$("$work/check" release "$catalogue" "$package" "$temp/$ordinal.part" <<< "$release") || return 1
    IFS=$'\t' read -r version deb digest bytes url <<< "$metadata"
    dpkg --compare-versions "$version" ge "$minimum_version" ||
        { echo "Provider version below baseline: $repository" >&2; return 1; }
    file="$destination/$deb"
    request --output "$file" "$url" ||
        { rm -f -- "$file"; echo "Cannot fetch package: $deb" >&2; return 1; }
    if [[ "$(stat -c '%s' -- "$file")" != "$bytes" ]] ||
        ! printf '%s  %s\n' "$digest" "$file" | sha256sum --check --status; then
        rm -f -- "$file"
        echo "Published package digest mismatch: $deb" >&2
        return 1
    fi
    mv -- "$temp/$ordinal.part" "$temp/$(printf '%04d' "$ordinal").json"
    printf 'Verified independent package: %s\n' "$deb"
}
if [[ "$command" == fetch ]]; then
    mkdir -p -- "$destination"
    destination=$(CDPATH='' cd -- "$destination" && pwd)
    [[ -z "$(find "$destination" -mindepth 1 -maxdepth 1 -print -quit)" ]] ||
        { echo 'Fetch destination must be empty' >&2; exit 1; }
    temp="$work/parts"
    mkdir "$temp"
    cleanup_fetch() {
        local id
        for id in $(jobs -pr); do kill "$id" 2>/dev/null || :; done
        rm -rf -- "$work"
    }
    trap cleanup_fetch EXIT
    "$work/check" select "$catalogue" "${requested[@]}" > "$work/selection"
    mapfile -t chosen < "$work/selection"
    active=0
    for i in "${!chosen[@]}"; do
        fetch_one "${chosen[$i]}" "$i" "$temp" &
        active=$((active+1))
        if ((active >= 4)); then
            wait -n
            active=$((active-1))
        fi
    done
    wait
    mapfile -t complete < <(find "$temp" -maxdepth 1 -name '*.json' -type f)
    (("${#complete[@]}" == "${#chosen[@]}")) || {
        echo 'Incomplete native provider snapshot; refusing partial catalogue' >&2
        exit 1
    }
    {
        printf '[\n'
        separator=
        for part in "$temp"/*.json; do
            printf '%s' "$separator"
            cat "$part"
            separator=,
        done
        printf ']\n'
    } > "$destination/providers.json"
fi
if [[ "$command" != fetch ]]; then
    destination=$(CDPATH='' cd -- "$destination" && pwd)
fi
verify
if [[ "$command" == install ]]; then
    paths=()
    for package in "${packages[@]}"; do paths+=("$destination/$package"); done
    apt=(/usr/bin/apt-get -o DPkg::Lock::Timeout=300 install -y --no-install-recommends)
    if ((EUID != 0)); then apt=(/usr/bin/sudo -- "${apt[@]}"); fi
    "${apt[@]}" "${paths[@]}"
fi
printf 'Qualified independent provider snapshot: %s packages\n' "${#packages[@]}"
