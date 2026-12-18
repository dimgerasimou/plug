# fish completion for plug

set -l cmds menu list set next prev watch

function __plug_names
    set -l input
    contains -- -i (commandline -opc); and set input -i
    plug $input list 2>/dev/null | string sub -s 3
end

complete -c plug -f
complete -c plug -s i -d 'Inputs (sources) instead of outputs'
complete -c plug -s c -r -F -d 'Configuration file'
complete -c plug -s v -d 'Print the version'
complete -c plug -n "not __fish_seen_subcommand_from $cmds" -a menu  -d 'Pick in a menu'
complete -c plug -n "not __fish_seen_subcommand_from $cmds" -a list  -d 'List devices'
complete -c plug -n "not __fish_seen_subcommand_from $cmds" -a set   -d 'Use a device'
complete -c plug -n "not __fish_seen_subcommand_from $cmds" -a next  -d 'Use the next device'
complete -c plug -n "not __fish_seen_subcommand_from $cmds" -a prev  -d 'Use the previous device'
complete -c plug -n "not __fish_seen_subcommand_from $cmds" -a watch -d 'Print JSON on every change'
complete -c plug -n "__fish_seen_subcommand_from set" -a '(__plug_names)'
