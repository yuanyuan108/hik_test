#!/bin/sh

# Board-side helper script for quickly mounting NFS, loading drivers,
# copying the sensor parameter file, and starting the VLC preview demo.
#
# After board reboot, /home may be a temporary filesystem. Keep this script
# in the NFS project directory and run:
#   mount -t nfs 192.168.1.1:/mnt/nfs_share /mnt -o nolock
#   sh /mnt/Vlc_exec/board_run_demo.sh

NFS_SERVER="192.168.1.1"
NFS_SHARE="/mnt/nfs_share"
MOUNT_POINT="/mnt"
PROJECT_DIR="${MOUNT_POINT}/Vlc_exec"
HOME_SHORTCUT="/home/run_demo.sh"
PC_IP="${1:-192.168.1.2}"
DEMO_PORT="${2:-1234}"
SENSOR_PARAM="imx415_mipi_attr.hex"
TIME_SYNC_FILE="${PROJECT_DIR}/pc_tools/time_sync.txt"

set -e

log()
{
    echo "[run_demo] $*"
}

mount_nfs()
{
    if [ -d "${PROJECT_DIR}" ]; then
        log "${PROJECT_DIR} exists, skip NFS mount"
        return 0
    fi

    if mount | grep " ${MOUNT_POINT} " >/dev/null 2>&1; then
        log "${MOUNT_POINT} is already mounted"
        return 0
    fi

    log "mount ${NFS_SERVER}:${NFS_SHARE} to ${MOUNT_POINT}"
    if ! mount -t nfs "${NFS_SERVER}:${NFS_SHARE}" "${MOUNT_POINT}" -o nolock; then
        if [ -d "${PROJECT_DIR}" ]; then
            log "mount failed, but ${PROJECT_DIR} exists, continue"
            return 0
        fi

        log "mount failed and ${PROJECT_DIR} does not exist"
        exit 1
    fi
}

check_project()
{
    if [ ! -x "${PROJECT_DIR}/demo" ]; then
        log "cannot find ${PROJECT_DIR}/demo"
        log "check NFS path: ${NFS_SERVER}:${NFS_SHARE}"
        exit 1
    fi
}

install_home_shortcut()
{
    if [ -f "$0" ] && [ "$0" != "${HOME_SHORTCUT}" ]; then
        cp "$0" "${HOME_SHORTCUT}"
        chmod +x "${HOME_SHORTCUT}"
        log "installed temporary shortcut: ${HOME_SHORTCUT}"
    fi
}

load_drivers()
{
    if [ -e "/proc/driver/isp" ] && [ -e "/proc/driver/vpu" ] && [ -e "/proc/driver/enc" ]; then
        log "media drivers look loaded, skip driver script"
        return 0
    fi

    log "load media drivers"
    cd "${PROJECT_DIR}/driver"
    ./load_modules_FH8862.sh
}

copy_sensor_param()
{
    log "copy sensor parameter to /home"
    cp "${PROJECT_DIR}/lib/${SENSOR_PARAM}" "/home/${SENSOR_PARAM}"
}

sync_time_from_pc()
{
    PC_TIME_TEXT=""
    PC_TIME_BUSYBOX=""
    PC_TIME_EPOCH=""

    if [ ! -f "${TIME_SYNC_FILE}" ]; then
        log "time sync file not found, skip auto time sync"
        log "start PC helper first if you want automatic standard time"
        return 0
    fi

    {
        read PC_TIME_TEXT
        read PC_TIME_BUSYBOX
        read PC_TIME_EPOCH
    } < "${TIME_SYNC_FILE}"

    if [ -z "${PC_TIME_TEXT}" ]; then
        log "time sync file is empty, skip auto time sync"
        return 0
    fi

    log "sync board time from PC: ${PC_TIME_TEXT}"
    if date -s "${PC_TIME_TEXT}" >/dev/null 2>&1; then
        log "board time: $(date)"
        return 0
    fi

    if [ -n "${PC_TIME_BUSYBOX}" ] && date -s "${PC_TIME_BUSYBOX}" >/dev/null 2>&1; then
        log "board time: $(date)"
        return 0
    fi

    if [ -n "${PC_TIME_EPOCH}" ] && date -s "@${PC_TIME_EPOCH}" >/dev/null 2>&1; then
        log "board time: $(date)"
        return 0
    fi

    log "auto time sync failed, continue with current board time: $(date)"
    return 0
}

prepare_gpio_lab()
{
    if [ ! -f "${PROJECT_DIR}/gpio_lab/fh_gpio_lab.ko" ]; then
        log "gpio lab driver not found, stream led disabled"
        return 0
    fi

    if grep "^fh_gpio_lab " /proc/modules >/dev/null 2>&1; then
        log "gpio lab driver already loaded"
    else
        log "load gpio lab driver"
        if ! insmod "${PROJECT_DIR}/gpio_lab/fh_gpio_lab.ko"; then
            log "load gpio lab driver failed, stream led disabled"
            return 0
        fi
    fi

    rm -f /dev/fh_gpio_lab
    mknod /dev/fh_gpio_lab c 246 0
    chmod 666 /dev/fh_gpio_lab
}

stop_old_demo()
{
    if pidof demo >/dev/null 2>&1; then
        log "stop old demo process"
        killall demo
        sleep 1
    fi
}

start_demo()
{
    log "start demo, VLC target ${PC_IP}:${DEMO_PORT}"
    cd "${PROJECT_DIR}"
    ./demo "${PC_IP}" "${DEMO_PORT}" &
}

mount_nfs
check_project
install_home_shortcut
stop_old_demo
load_drivers
copy_sensor_param
sync_time_from_pc
prepare_gpio_lab
start_demo

log "done"
