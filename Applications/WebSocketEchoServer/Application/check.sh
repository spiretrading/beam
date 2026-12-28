#!/bin/bash
APPLICATION="WebSocketEchoServer"
PID_FILE="pid.lock"
SHOW_RUNNING=false
FORCE_REPORT=false
existing_pid=""

is_process_running() {
  local pid=$1
  if [[ ! "$pid" =~ ^[1-9][0-9]*$ ]]; then
    return 1
  fi
  local state
  if ! state=$(ps -p "$pid" -o stat= 2> /dev/null); then
    if kill -0 "$pid" 2> /dev/null; then
      return 2
    fi
    return 1
  fi
  [[ "$state" != *Z* ]]
}

identify_process() {
  local pid=$1
  if [[ "$(uname -s)" == "Linux" ]]; then
    local executable
    executable=$(readlink "/proc/$pid/exe" 2> /dev/null) || return 2
    local directory
    directory=$(readlink "/proc/$pid/cwd" 2> /dev/null) || return 2
    local target
    target=$(readlink -f "$APPLICATION" 2> /dev/null) || return 2
    [[ "${executable% (deleted)}" == "$target" &&
      "$directory" == "$(pwd -P)" ]] || return 1
  else
    if ! command -v lsof > /dev/null; then
      echo "Error: lsof is required to identify $APPLICATION." >&2
      return 2
    fi
    local files
    files=$(lsof -a -p "$pid" -d cwd,txt -Ffn 2> /dev/null) || return 2
    local descriptor
    local field
    local has_executable=false
    local has_directory=false
    while IFS= read -r field; do
      case "$field" in
        f*) descriptor=${field#f} ;;
        n*)
          if [[ "$descriptor" == "cwd" && "${field#n}" -ef . ]]; then
            has_directory=true
          elif [[ "$descriptor" == "txt" ]] &&
              [[ "${field#n}" -ef "$APPLICATION" ||
                "${field#n}" == "$(pwd -P)/$APPLICATION" ]]; then
            has_executable=true
          fi
          ;;
      esac
    done <<< "$files"
    $has_executable && $has_directory || return 1
  fi
  kill -0 "$pid" 2> /dev/null || return 2
}

usage() {
  cat <<EOF
Usage: $0 [-a] [-f] [-h] [-p pid]

Options:
  -a   Report only when $APPLICATION is running (silent otherwise)
  -f   Always report status (running or not)
  -h   Show this help
  -p   Check a specific PID
EOF
}

while getopts "afhp:" opt; do
  case "$opt" in
    a) SHOW_RUNNING=true ;;
    f) FORCE_REPORT=true ;;
    h) usage; exit 0 ;;
    p) existing_pid=$OPTARG ;;
    *) usage; exit 1 ;;
  esac
done
if [[ -z "$existing_pid" && -f "$PID_FILE" ]]; then
  existing_pid=$(<"$PID_FILE") || exit 2
fi
if [[ -n "$existing_pid" ]]; then
  status=0
  if is_process_running "$existing_pid"; then
    identify_process "$existing_pid" || status=$?
    if((status == 2)); then
      is_process_running "$existing_pid" || status=$?
    fi
  else
    status=$?
  fi
  if((status == 0)); then
    if $SHOW_RUNNING || $FORCE_REPORT; then
      echo "$APPLICATION is running (pid $existing_pid)."
    fi
    exit 0
  elif((status != 1)); then
    echo "Error: Unable to identify $APPLICATION (pid $existing_pid)." >&2
    exit "$status"
  fi
fi
if $SHOW_RUNNING && ! $FORCE_REPORT; then
  exit 1
fi
echo "$APPLICATION is not running."
exit 1
