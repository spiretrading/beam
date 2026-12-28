#!/bin/bash
APPLICATION="WebSocketEchoServer"
CONFIG_FILE="config.yml"
LOG_DIR="./logs"
LOCK_CONFLICT=75
dry_run=false
for argument in "$@"; do
  if [[ "$argument" == "--dry-run" ]]; then
    dry_run=true
  fi
done
if $dry_run; then
  echo "[DRY RUN] Starting $APPLICATION"
  echo "  Executable: ./$APPLICATION"
  echo "  Configuration: ./$CONFIG_FILE"
fi
platform=$(uname -s) || exit 1
if [[ "$platform" == "Linux" ]]; then
  lock_command=(flock -n -E "$LOCK_CONFLICT")
else
  lock_command=(lockf -s -t 0)
fi
has_lock_conflict=false
if ! $dry_run && command -v "${lock_command[0]}" > /dev/null &&
    { exec 9>> .instance.lock; } 2> /dev/null; then
  lock_status=0
  "${lock_command[@]}" 9 2> /dev/null || lock_status=$?
  if((lock_status != 0)); then
    exec 9>&-
    if((lock_status == LOCK_CONFLICT)); then
      has_lock_conflict=true
    fi
  fi
fi
trap 'exit 1' HUP INT TERM
pid=""
status=0
BEAM_DRY_RUN=$dry_run ./check.sh > /dev/null || status=$?
if((status == 0)); then
  pid=$(<pid.lock)
elif((status != 1)); then
  exit "$status"
elif $has_lock_conflict; then
  echo "Error: $APPLICATION is already starting or running." >&2
  exit 1
fi
if [[ ! -f "$APPLICATION" || ! -x "$APPLICATION" ]]; then
  echo "Error: $APPLICATION is missing or not executable." >&2
  exit 1
fi
if [[ ! -f "$CONFIG_FILE" ]]; then
  echo "Error: $CONFIG_FILE does not exist." >&2
  exit 1
fi
if [[ "$platform" != "Linux" ]] && ! command -v lsof > /dev/null; then
  echo "Error: lsof is required to identify $APPLICATION." >&2
  exit 1
fi
if $dry_run; then
  if [[ -n "$pid" ]]; then
    echo "  Status: Running (pid $pid)"
    echo "No action required."
    exit 0
  fi
  echo "  Status: Not running"
  if command -v "${lock_command[0]}" > /dev/null; then
    echo "  Would try to acquire instance lock .instance.lock"
    echo "  Would abort startup if the lock is held"
  fi
fi
log_name="srv_*.log"
if [[ -z "$pid" ]]; then
  if $dry_run; then
    if [[ ! -w . || ! -x . ]]; then
      echo "Error: Cannot create files in $(pwd -P)." >&2
      exit 1
    fi
    if [[ -e pid.lock && ( ! -f pid.lock || ! -w pid.lock ) ]]; then
      echo "Error: Cannot write pid.lock." >&2
      exit 1
    fi
    if [[ ! -d "$LOG_DIR" && ( -e "$LOG_DIR" || -L "$LOG_DIR" ) ]]; then
      echo "Error: $LOG_DIR is not a directory." >&2
      exit 1
    elif [[ ! -d "$LOG_DIR" ]]; then
      echo "  Would create directory $LOG_DIR"
    fi
  else
    mkdir -p "$LOG_DIR" || exit 1
  fi
  for existing_log in srv_*.log; do
    if [[ -f "$existing_log" ]]; then
      if [[ ! -s "$existing_log" ]]; then
        if $dry_run; then
          echo "  Would remove empty log $existing_log"
        else
          rm "$existing_log" || exit 1
        fi
        continue
      fi
      archive="$LOG_DIR/${existing_log##*/}"
      if $dry_run; then
        if [[ -d "$LOG_DIR" && ( ! -w "$LOG_DIR" || ! -x "$LOG_DIR" ) ]]; then
          echo "Error: Cannot archive $existing_log in $LOG_DIR." >&2
          exit 1
        fi
        if [[ -e "$archive" ]]; then
          archive="$archive.<unique suffix>"
        fi
        echo "  Would archive $existing_log to $archive"
        continue
      fi
      if [[ -e "$archive" ]]; then
        archive=$(mktemp "$archive.XXXXXX") || exit 1
      fi
      mv "$existing_log" "$archive" || exit 1
    fi
  done
  if $dry_run; then
    echo "  Would launch ./$APPLICATION"
    echo "  Would redirect output to srv_<timestamp>_<pid>.log"
    echo "  Would record process ID in pid.lock"
    echo "  Would wait up to 30 seconds for startup"
    exit 0
  fi
  log_name="srv_$(date '+%Y%m%d_%H_%M_%S')_$$.log"
  (set -o noclobber; : > "$log_name") || exit 1
  bash -c '
    echo "$$" > pid.lock || exit 1
    exec "$@"
  ' bash "./$APPLICATION" > "$log_name" 2>&1 &
  pid=$!
fi

deadline=$((SECONDS + 30))
while((SECONDS < deadline)); do
  status=0
  ./check.sh -p "$pid" > /dev/null || status=$?
  if((status == 1)); then
    if ! kill -0 "$pid" 2> /dev/null; then
      wait "$pid" 2> /dev/null
      echo "Error: $APPLICATION exited during startup; see $log_name." >&2
      exit 1
    fi
    sleep 0.5
    continue
  elif((status != 0)); then
    exit "$status"
  fi
  exit 0
done
echo "Error: $APPLICATION startup timed out; see $log_name." >&2
exit 1
