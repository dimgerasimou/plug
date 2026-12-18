# bash completion for plug

_plug()
{
	local cur prev words cword i cmd= input=
	_init_completion || return

	for ((i = 1; i < cword; i++)); do
		case ${words[i]} in
		-i) input=-i ;;
		-c) ((i++)) ;;
		--) return ;;
		-*) ;;
		*) [[ -z $cmd ]] && cmd=${words[i]} ;;
		esac
	done

	case $prev in
	-c) _filedir; return ;;
	esac

	case $cmd in
	'')
		if [[ $cur == -* ]]; then
			COMPREPLY=($(compgen -W '-i -c -v --' -- "$cur"))
		else
			COMPREPLY=($(compgen -W 'menu list set next prev watch' -- "$cur"))
		fi ;;
	set)
		local IFS=$'\n'
		COMPREPLY=($(compgen -W "$(plug $input list 2>/dev/null | cut -c3- | cut -f1)" -- "$cur")) ;;
	esac
}
complete -F _plug plug
