# Rules a recording was made with (userdata/logs/NAME.replay.rules, one
# VARIABLE=value a line). Sets the array "rules"; what you give yourself wins.
read_rules() {
  local line; rules=()
  [ -f "$1.rules" ] || return 0
  while IFS= read -r line; do
    case $line in EOTE_[A-Z]*=*) local name=${line%%=*}; [ -n "${!name:-}" ] || rules+=("$line");; esac
  done < "$1.rules"
  [ ${#rules[@]} -eq 0 ] || echo "  rules of this recording: ${rules[*]}"
}
