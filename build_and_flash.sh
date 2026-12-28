#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
APP_DIR="${ROOT}/apps/tuya.ai/your_chat_bot"
HOST_OS="$(uname -s)"
case "${HOST_OS}" in
    Linux)
        PETOI_TUYA_FW_DIR="${PETOI_TUYA_FW_DIR:-/run/user/1000/gvfs/smb-share:server=ds224plus.local,share=petoispace/Quaddle/Upload_Firmwares/Firmwares/Tuya}"
        ;;
    Darwin)
        PETOI_TUYA_FW_DIR="${PETOI_TUYA_FW_DIR:-/Volumes/PetoiSpace/Quaddle/Upload_Firmwares/Firmwares/Tuya}"
        ;;
    *)
        echo "Unsupported operating system: ${HOST_OS}" >&2
        builtin exit 1
        ;;
esac
PETOI_TUYA_FW_HIST_DIR="${PETOI_TUYA_FW_DIR}/Histories"

# ./build_and_flash.sh starts a child shell, so this cannot nest into the
# caller's terminal. Skip export.sh if this process already has the project venv.
if [ "${VIRTUAL_ENV:-}" != "${ROOT}/.venv" ]; then
    # export.sh reads unset VIRTUAL_ENV and may fail tos.py completion on Bash 3.2.
    set +eu
    # shellcheck disable=SC1091
    . "${ROOT}/export.sh"
    set -euo pipefail
fi

# export.sh replaces exit() with "leave the venv". Restore real exit so
# a missing serial port cannot deactivate the venv and keep running.
unset -f exit 2>/dev/null || true

TOS=("${OPEN_SDK_PYTHON:-${ROOT}/.venv/bin/python}" "${ROOT}/tos.py")

cd "${APP_DIR}"
export PYTHONUNBUFFERED=1

find_firmware_bin() {
    local src="" config="${APP_DIR}/.build/cache/using.config" name version
    # Prefer the active target when older versions are still present.
    if [ -f "${config}" ]; then
        name="$(sed -n 's/^CONFIG_PROJECT_NAME="\(.*\)"$/\1/p' "${config}")"
        version="$(sed -n 's/^CONFIG_PROJECT_VERSION="\(.*\)"$/\1/p' "${config}")"
        if [ -n "${name}" ] && [ -n "${version}" ]; then
            src="${APP_DIR}/.build/bin/${name}_QIO_${version}.bin"
            if [ ! -f "${src}" ]; then
                src="${APP_DIR}/dist/${name}_${version}/${name}_QIO_${version}.bin"
            fi
            if [ -f "${src}" ]; then
                printf '%s' "${src}"
            fi
            return 0
        fi
    fi
    if [ -d "${APP_DIR}/.build/bin" ]; then
        src="$(find "${APP_DIR}/.build/bin" -maxdepth 1 -type f -name '*_QIO_*.bin' | head -n 1 || true)"
    fi
    if [ -z "${src}" ] && [ -d "${APP_DIR}/dist" ]; then
        src="$(find "${APP_DIR}/dist" -type f -name '*_QIO_*.bin' | head -n 1 || true)"
    fi
    printf '%s' "${src}"
}

firmware_bin_digest() {
    local path="$1"
    if [ -z "${path}" ] || [ ! -f "${path}" ]; then
        return 0
    fi
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "${path}" | awk '{print $1}'
    else
        shasum -a 256 "${path}" | awk '{print $1}'
    fi
}

dated_qio_bin_name() {
    local base="$1"
    local stamp="$2"
    local dest

    dest="$(printf '%s\n' "${base}" | sed -E "s/_[0-9]+(\.[0-9]+)+\.bin$/_${stamp}.bin/")"
    if [ "${dest}" = "${base}" ]; then
        dest="${base%.bin}_${stamp}.bin"
    fi
    printf '%s' "${dest}"
}

# Compare only the newest YYYYMMDD_HHMM copy in this directory.
copy_firmware_bin() {
    local src="$1" dir="$2" dated_base="$3" digest="$4"
    local prefix="${dated_base%_????????_????.bin}" latest="" existing latest_digest
    local LC_ALL=C
    for existing in "${dir}/${prefix}_"????????_????.bin; do
        [ -f "${existing}" ] || continue
        [[ "${existing##*/}" =~ _[0-9]{8}_[0-9]{4}\.bin$ ]] || continue
        if [[ "${existing}" > "${latest}" ]]; then
            latest="${existing}"
        fi
    done

    if [ -n "${latest}" ]; then
        latest_digest="$(firmware_bin_digest "${latest}")"
        if [ "${latest_digest}" = "${digest}" ]; then
            echo "Firmware unchanged, skip copy: ${latest}"
            return 0
        fi
    fi

    if [ "${dir}" = "${PETOI_TUYA_FW_DIR}" ] && [ "${dir}" != "${ROOT}" ]; then
        archive_petoispace_firmware
    fi
    cp -f "${src}" "${dir}/${dated_base}"
    echo "Firmware copy: ${dir}/${dated_base}"
}

archive_petoispace_firmware() {
    local hist_dir="${PETOI_TUYA_FW_HIST_DIR}" existing
    mkdir -p "${hist_dir}"
    for existing in "${PETOI_TUYA_FW_DIR}"/your_chat_bot_QIO_*.bin; do
        if [ ! -f "${existing}" ]; then
            continue
        fi
        mv -f "${existing}" "${hist_dir}/$(basename "${existing}")"
        echo "Moved previous firmware to ${hist_dir}/$(basename "${existing}")"
    done
}

echo "Build in ${APP_DIR}"
BIN_BEFORE="$(find_firmware_bin)"
DIGEST_BEFORE="$(firmware_bin_digest "${BIN_BEFORE}")"

"${TOS[@]}" build

BIN_AFTER="$(find_firmware_bin)"
DIGEST_AFTER="$(firmware_bin_digest "${BIN_AFTER}")"

if [ -z "${DIGEST_AFTER}" ]; then
    echo "No QIO firmware found under ${APP_DIR}/.build/bin or dist" >&2
    builtin exit 1
fi

BASE="${BIN_AFTER##*/}"
DATED_BASE="$(dated_qio_bin_name "${BASE}" "$(date +%Y%m%d_%H%M)")"
copy_firmware_bin "${BIN_AFTER}" "${ROOT}" "${DATED_BASE}" "${DIGEST_AFTER}"
if [ ! -d "${PETOI_TUYA_FW_DIR}" ]; then
    echo "PetoiSpace Tuya firmware dir not mounted, skip publish: ${PETOI_TUYA_FW_DIR}" >&2
elif [[ "${BASE}" == your_chat_bot_QIO_*.bin ]]; then
    copy_firmware_bin "${BIN_AFTER}" "${PETOI_TUYA_FW_DIR}" "${DATED_BASE}" "${DIGEST_AFTER}"
else
    echo "Skip PetoiSpace publish (unexpected bin name): ${BASE}" >&2
fi

if [ "${DIGEST_BEFORE}" = "${DIGEST_AFTER}" ]; then
    echo "Firmware unchanged, skip flashing"
    builtin exit 0
fi

# Detect the serial port only when there is new firmware to flash.
# PORT can be supplied explicitly, e.g. PORT=/dev/ttyACM1 ./build_and_flash.sh.
if [ -z "${PORT:-}" ]; then
    case "${HOST_OS}" in
        Linux) PORT_CANDIDATES=(/dev/ttyACM* /dev/ttyUSB*) ;;
        Darwin) PORT_CANDIDATES=(/dev/cu.usbmodem*) ;;
    esac
    for candidate in "${PORT_CANDIDATES[@]}"; do
        if [ -c "${candidate}" ]; then
            PORT="${candidate}"
            break
        fi
    done
fi
if [ -z "${PORT:-}" ] || [ ! -c "${PORT}" ]; then
    echo "Serial port not found. Firmware saved; set PORT to an available serial device." >&2
    builtin exit 1
fi

echo "Flash ${PORT}"
"${TOS[@]}" flash -p "${PORT}"

echo "Flash done. Press Reset (do not hold Boot) to run the app."
