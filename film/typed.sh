# source me: real shell commands with a typing effect, for asciinema capture
say_cmd() { printf '\033[38;5;80mleash\033[0m \033[38;5;245m%s\033[0m \033[38;5;80m>\033[0m ' "${PWD##*/}"; local s="$1" i; for ((i=0;i<${#s};i++)); do printf '%s' "${s:i:1}"; sleep 0.045; done; sleep 0.35; printf '\n'; }
run() { say_cmd "$1"; eval "$1"; sleep "${2:-1.2}"; }
