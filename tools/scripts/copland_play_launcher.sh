#!/bin/sh
# copland_play_launcher.sh - installed by make_play_package.sh as "<package>/Copland Play".
#
# The one program that starts the Copland play version: it asks which Mac, then runs the package's
# copland_play through its emulator slot tool. It works from a terminal or by double-click, also
# through a link in another folder.
#
# It can also build its own package again from the latest work (--refresh, or the chooser's entry),
# by running the repository's make_play_package.sh with what VERSION.txt recorded.
#
# The package holds Apple's files (system software and ROMs). It must stay on this machine.
#
# Package:  Copland Play, VERSION.txt, README.txt, payload/bin/{copland_play,emu_slot.sh},
#           payload/{enduser,developer}/ (each a folder copland_play accepts as COPLAND_REPO_ROOT)
# State:    ${XDG_DATA_HOME:-$HOME/.local/share}/copland-play-package/<package id>/<edition>/
#           A new package starts from fresh disks; the two editions never share a disk.

set -u

MARKER='copland-play-package 1'
TITLE='Copland Play'

say() { printf '%s\n' "$*"; }
warn() { printf 'Copland Play: %s\n' "$*" >&2; }

SELF=$(readlink -f -- "$0") || { warn "cannot find my own location"; exit 1; }
PKG=$(dirname -- "$SELF")

usage() {
    cat <<'EOF'
Copland Play - start Copland in the emulator.

usage: "Copland Play" [options]

  --machine M          pm7500 (Power Macintosh 7500/100), pmg3dt (G3, beige desktop)
                       or pm7100 (7100/80). Without it you are asked.
  --developer          use the developer images (they answer the debugger for you).
                       The default is the end-user disks.
  --ram MB             memory of the emulated Mac (default 128)
  --fresh              start over with a fresh disk (your changes on it are lost)
  --skip-disk-check    start even if the disk check finds problems
  --version            what is in this package
  --where              where the disks and logs are kept
  --refresh            build this package again from the latest work (asks first)
  --enduser FOLDER     with --refresh: take the end-user disks from this folder
  --remove-old-disks   remove the disks of older packages (asks first)
  --help               this text
EOF
}

# ------------------------------------------------------------------ dialogs

if [ -z "${DISPLAY:-}" ]; then UI=none
elif command -v kdialog >/dev/null 2>&1; then UI=kdialog
elif command -v zenity >/dev/null 2>&1; then UI=zenity
else UI=none
fi

markup() { printf '%s' "$1" | sed 's/&/\&amp;/g; s/</\&lt;/g; s/>/\&gt;/g'; }

# ui_error TEXT - always on stderr; also in a window when there is no terminal
ui_error() {
    warn "$1"
    [ -t 1 ] && return 0
    case $UI in
    kdialog) kdialog --title "$TITLE" --error "$1" >/dev/null 2>&1 7>&- ;;
    zenity) zenity --error --no-markup --title "$TITLE" --width 460 --text "$1" >/dev/null 2>&1 7>&- ;;
    *)
        if [ -n "${DISPLAY:-}" ] && command -v xmessage >/dev/null 2>&1; then
            printf '%s\n' "$1" | xmessage -center -file - >/dev/null 2>&1 7>&-
        fi
        ;;
    esac
    return 0
}

# ui_confirm TEXT - 0 only for a clear yes
ui_confirm() {
    case $UI in
    kdialog) kdialog --title "$TITLE" --warningcontinuecancel "$1" >/dev/null 2>&1 7>&- ;;
    zenity) zenity --question --no-markup --title "$TITLE" --width 460 --text "$1" >/dev/null 2>&1 7>&- ;;
    *)
        [ -t 0 ] || return 1
        printf '%s\nType y to go on: ' "$1" >&2
        IFS= read -r answer || return 1
        case $answer in y | Y | yes) return 0 ;; esac
        return 1
        ;;
    esac
}

# ui_info TEXT - on stdout in a terminal, else in a window
ui_info() {
    if [ -t 1 ]; then
        say "$1"
        return 0
    fi
    case $UI in
    kdialog) kdialog --title "$TITLE" --msgbox "$1" >/dev/null 2>&1 7>&- ;;
    zenity) zenity --info --no-markup --title "$TITLE" --width 460 --text "$1" >/dev/null 2>&1 7>&- ;;
    *)
        if [ -n "${DISPLAY:-}" ] && command -v xmessage >/dev/null 2>&1; then
            printf '%s\n' "$1" | xmessage -center -file - >/dev/null 2>&1 7>&-
        fi
        ;;
    esac
    return 0
}

# ui_menu TEXT DEFAULT_TAG TAG LABEL [TAG LABEL ...] - prints the chosen tag.
# 1 = cancelled, 2 = there is no way to ask.
ui_menu() {
    text=$1
    default=$2
    shift 2
    case $UI in
    kdialog)
        deflabel=
        is_tag=1
        for a in "$@"; do
            if [ "$is_tag" = 1 ]; then tag=$a; is_tag=0; else
                [ "$tag" = "$default" ] && deflabel=$a
                is_tag=1
            fi
        done
        kdialog --title "$TITLE" --default "$deflabel" --menu "$text" "$@" 2>/dev/null 7>&- || return 1
        ;;
    zenity)
        n=$(($# / 2))
        while [ "$n" -gt 0 ]; do
            tag=$1
            label=$2
            shift 2
            if [ "$tag" = "$default" ]; then on=TRUE; else on=FALSE; fi
            set -- "$@" "$on" "$tag" "$label"
            n=$((n - 1))
        done
        zenity --list --radiolist --title "$TITLE" --width 460 --height "${MENU_HEIGHT:-360}" --text "$(markup "$text")" \
            --column ' ' --column Tag --column Choice --hide-column=2 --print-column=2 --hide-header "$@" \
            2>/dev/null 7>&- || return 1
        ;;
    *)
        [ -t 0 ] || return 2
        printf '%s\n' "$text" >&2
        i=0
        defnum=
        tags=
        is_tag=1
        for a in "$@"; do
            if [ "$is_tag" = 1 ]; then
                i=$((i + 1))
                tags="$tags $a"
                [ "$a" = "$default" ] && defnum=$i
                is_tag=0
            else
                printf '  %s) %s\n' "$i" "$a" >&2
                is_tag=1
            fi
        done
        while :; do
            printf 'Number (q to cancel)%s: ' "${defnum:+ [$defnum]}" >&2
            IFS= read -r answer || return 1
            [ -n "$answer" ] || answer=$defnum
            case $answer in q | Q) return 1 ;; esac
            i=0
            for tag in $tags; do
                i=$((i + 1))
                if [ "$answer" = "$i" ]; then say "$tag"; return 0; fi
            done
        done
        ;;
    esac
}

# the Options dialog; changes DEVELOPER and FRESH, leaves them alone on cancel
ui_options() {
    d=off
    f=off
    [ "$DEVELOPER" = 1 ] && d=on
    [ "$FRESH" = 1 ] && f=on
    l1='Developer images (answers the debugger for you)'
    l2='Start over with a fresh disk'
    case $UI in
    kdialog)
        chosen=$(kdialog --title "$TITLE" --separate-output --checklist "Options: click a line to turn it on (highlighted) or off, then press OK" \
            developer "$l1" "$d" fresh "$l2" "$f" 2>/dev/null) || return 0
        ;;
    zenity)
        if [ "$d" = on ]; then d=TRUE; else d=FALSE; fi
        if [ "$f" = on ]; then f=TRUE; else f=FALSE; fi
        chosen=$(zenity --list --checklist --title "$TITLE" --width 460 --height 260 --text Options \
            --column ' ' --column Tag --column Option --hide-column=2 --print-column=2 --hide-header \
            --separator=' ' "$d" developer "$l1" "$f" fresh "$l2" 2>/dev/null) || return 0
        ;;
    *)
        printf 'Options\n  1) %s [now %s]\n  2) %s [now %s]\n' "$l1" "$d" "$l2" "$f" >&2
        printf 'Type the numbers that shall be on (for example "1 2"), 0 for none, Enter to keep: ' >&2
        IFS= read -r answer || return 0
        [ -n "$answer" ] || return 0
        chosen=
        case $answer in *1*) chosen=developer ;; esac
        case $answer in *2*) chosen="$chosen fresh" ;; esac
        ;;
    esac
    DEVELOPER=0
    FRESH=0
    FRESH_FROM_DIALOG=0
    for c in $chosen; do
        case $c in
        developer) DEVELOPER=1 ;;
        fresh) FRESH=1; FRESH_FROM_DIALOG=1 ;;
        esac
    done
}

# ------------------------------------------------------------------ refresh
#
# Why replacing the package under the running launcher is safe: make_play_package.sh never writes
# into an existing file of the package. It builds a new folder, renames the old one aside, renames
# the new one into place and removes the old one, so this shell keeps reading its own unchanged
# (unlinked) script file through the descriptor it holds. It does not rely only on that: all of
# the refresh is in functions, parsed in full before the packager starts, and after a replaced
# package do_refresh never returns: it ends in exec (the new launcher) or exit. The one thing
# read by path afterwards is the new package's VERSION.txt and "Copland Play".

# refresh_fail TEXT - the refresh did not happen: exit 1 in a terminal, else return 1
refresh_fail() {
    ui_error "$1"
    [ ! -t 1 ] || exit 1
    return 1
}

# a Mac of this package (either edition) holds the lock of its disk
mac_running() {
    for l in "$BASE/$ID"/*/*.lock; do
        [ -f "$l" ] || continue
        (flock -n 7) 7>>"$l" 2>/dev/null || return 0
    done
    return 1
}

# built_of FOLDER MACHINE - the "built:" line of the end-user build text, read as the packager does
built_of() {
    set -- "$1/$2"/Copland_*_EndUser_build.txt
    b=
    if [ $# = 1 ] && [ -f "$1" ]; then b=$(sed -n 's/^built: *//p' "$1" | head -n 1); fi
    printf '%s' "${b:-unknown (no single build text)}"
}

# shown_list NAMES - "a:b:c" as "a, b, c"
shown_list() { printf '%s' "$1" | sed 's/:/, /g'; }

refresh_text() { # FOLDER TESTERS SKIPPED
    if [ "$2" = yes ]; then t='Tester programs are added again.'; else t='No tester programs are added.'; fi
    if [ "$2" = yes ] && [ -n "$3" ]; then
        t="$t
Left off the end-user disks: $(shown_list "$3")"
    fi
    cat <<EOF
Refresh the disks from the latest work?

Developer images: the repository's current promoted images.
End-user disks: taken from
$1
  pm7500 built: $(built_of "$1" pm7500)
  pmg3dt built: $(built_of "$1" pmg3dt)
  pm7100 built: $(built_of "$1" pm7100)
$t

The refreshed package starts from fresh disks. The disks you have now
stay stored until you remove them ("Copland Play" --remove-old-disks).
It takes about a minute.
EOF
}

# do_refresh [FOLDER] - 0: cancelled, nothing done. 1: failed, the package is as it was (only
# without a terminal; with one it exits). After a new package is in place it execs or exits.
do_refresh() {
    repo=$(field rebuild_repo)
    folder=$(field rebuild_enduser)
    testers=$(field rebuild_testers)
    ppc=$(field rebuild_ppc_image)
    ia=$(field rebuild_ia_image)
    skip_ppc=$(field rebuild_enduser_skip_ppc)
    link=$(field rebuild_alias)
    given_label=$(field rebuild_label)
    [ -z "${1:-}" ] || folder=$1

    if [ -z "$repo" ] || [ -z "$(field rebuild_enduser)" ]; then
        refresh_fail "This package was made by an older packager, so it cannot refresh itself.
Build it again by hand, in the repository folder:

  sh tools/scripts/make_play_package.sh --out \"$PKG\" --enduser FOLDER --force

FOLDER holds pm7500, pmg3dt and pm7100 with the end-user disks. Add --alias PATH for the link,
and --testers --ppc-image IMAGE --ia-image IMAGE for the tester programs."
        return 1
    fi
    if mac_running; then
        refresh_fail "A Mac of this package is running. Close its window first, then refresh."
        return 1
    fi
    packager=$repo/tools/scripts/make_play_package.sh
    if [ ! -f "$packager" ]; then
        refresh_fail "Cannot refresh: the packager is not there any more:
$packager"
        return 1
    fi

    # ask; the folder can be changed, and the question is then shown again
    while :; do
        if [ ! -d "$folder" ]; then
            if [ "$UI" = none ]; then
                refresh_fail "Cannot refresh: there is no end-user folder
$folder
Name another one with --refresh --enduser FOLDER."
                return 1
            fi
            answer=$(ui_menu "The end-user folder is not there:
$folder" other other 'Choose another end-user folder…' cancel 'Cancel') || return 0
        else
            folder=$(readlink -f -- "$folder")
            if [ "$UI" = none ]; then
                if [ ! -t 0 ]; then
                    refresh_fail "Cannot ask for confirmation here. Run --refresh in a terminal."
                    return 1
                fi
                ui_confirm "$(refresh_text "$folder" "$testers" "$skip_ppc")" || return 0
                break
            fi
            answer=$(MENU_HEIGHT=540 # this shell only
                ui_menu "$(refresh_text "$folder" "$testers" "$skip_ppc")" refresh \
                refresh 'Refresh with these end-user disks' \
                other 'Choose another end-user folder…' \
                cancel 'Cancel') || return 0
        fi
        case $answer in
        refresh) break ;;
        other)
            start=$(dirname -- "$folder")
            [ -d "$start" ] || start=$repo
            case $UI in
            kdialog) picked=$(kdialog --title "$TITLE" --getexistingdirectory "$start" 2>/dev/null) || picked= ;;
            zenity)
                picked=$(zenity --file-selection --directory --title "$TITLE" --filename="$start/" 2>/dev/null) ||
                    picked=
                ;;
            esac
            [ -z "$picked" ] || folder=$picked
            ;;
        *) return 0 ;;
        esac
    done

    # once more: a Mac may have been started while the question was open
    if mac_running; then
        refresh_fail "A Mac of this package is running. Close its window first, then refresh."
        return 1
    fi

    logs=$BASE/refresh-logs
    if ! base_ok || { [ -L "$logs" ] && ! inside_base "$logs"; } || ! mkdir -p -- "$logs"; then
        refresh_fail "Cannot use the log folder $logs."
        return 1
    fi
    log=$logs/$(date +%Y%m%d_%H%M%S).log
    [ ! -e "$log" ] || log=${log%.log}_$$.log

    set -- "$packager" --out "$PKG" --enduser "$folder"
    [ "$testers" != yes ] || set -- "$@" --testers --ppc-image "$ppc" --ia-image "$ia"
    [ "$testers" != yes ] || [ -z "$skip_ppc" ] || set -- "$@" --enduser-skip-ppc "$skip_ppc"
    [ -z "$link" ] || set -- "$@" --alias "$link"
    [ -z "$given_label" ] || set -- "$@" --label "$given_label"
    set -- "$@" --force

    cd / || : # the folder we were started in may be inside the package that gets replaced

    if [ -t 1 ]; then
        say "Copland Play: refreshing the disks (about a minute). Log: $log"
    elif command -v notify-send >/dev/null 2>&1; then
        notify-send "$TITLE" 'Refreshing the disks. This takes about a minute.' >/dev/null 2>&1 7>&- &
    elif [ "$UI" = kdialog ]; then
        kdialog --title "$TITLE" --passivepopup 'Refreshing the disks. This takes about a minute.' 60 \
            >/dev/null 2>&1 7>&- &
    fi

    trap ':' INT TERM # the packager cleans up after itself; stay to report
    if [ -t 1 ]; then
        rm -f -- "$log.status"
        {
            trap ':' INT TERM
            (cd -- "$repo" && exec sh "$@") </dev/null
            echo "$?" >"$log.status"
        } 2>&1 | tee -i -- "$log"
        rc=$(cat -- "$log.status" 2>/dev/null)
        rc=${rc:-130}
        rm -f -- "$log.status"
    else
        (cd -- "$repo" && exec sh "$@") </dev/null >"$log" 2>&1
        rc=$?
    fi
    trap - INT TERM

    new_id=
    [ ! -r "$VERSION_FILE" ] || new_id=$(field id)
    # the packager's own message: from its last line to the end (some messages have several lines)
    why=$(awk '/^make_play_package\.sh:/ { n = 0 } { line[++n] = $0 }
        END { for (i = 1; i <= n && i <= 12; i++) print line[i] }' "$log" | tr '<>' '()')

    if [ -z "$new_id" ] || [ ! -r "$PKG/Copland Play" ]; then
        ui_error "The refresh failed and the package folder is not in place.
The previous package may be next to it, named like
$PKG.old-NUMBER

$why

The log is $log"
        exit 1
    fi
    if [ "$rc" != 0 ] && [ "$new_id" = "$ID" ]; then
        hint=
        if grep -q '^make_play_package\.sh: uncommitted changes in copland_play' "$log"; then
            hint='
What to do: commit those changes, or run the packager by hand with --uncommitted-play.'
        fi
        ui_error "The refresh failed. The package is as it was.

$why
$hint
The log is $log"
        [ ! -t 1 ] || exit "$rc"
        return 1
    fi

    # from here the package is the new one: exec or exit, never return
    if [ "$rc" != 0 ]; then
        ui_error "The new package is in place, but the packager reported a problem.

$why

The log is $log"
        [ ! -t 1 ] || exit "$rc"
    else
        room=$(sed -n '/^  free space per disk:$/,$p' "$log" | grep -e '^  free space' -e '^    ')
        ui_info "The disks are refreshed.

$(field label)
${room:+
$room
}
The log is $log"
        [ ! -t 1 ] || exit 0
    fi
    exec "$PKG/Copland Play"
    exit 1
}

# ------------------------------------------------------------------ arguments

MACHINE=
DEVELOPER=0
RAM=
FRESH=0
FRESH_FROM_DIALOG=0
SKIP=0
MODE=play
NEW_ENDUSER=
MENU_HEIGHT=

while [ $# -gt 0 ]; do
    case $1 in
    --machine)
        [ $# -ge 2 ] || { warn "--machine needs a value"; exit 2; }
        MACHINE=$2
        shift
        ;;
    --ram)
        [ $# -ge 2 ] || { warn "--ram needs a value"; exit 2; }
        RAM=$2
        shift
        ;;
    --developer) DEVELOPER=1 ;;
    --fresh) FRESH=1 ;;
    --skip-disk-check) SKIP=1 ;;
    --version) MODE=version ;;
    --where) MODE=where ;;
    --remove-old-disks) MODE=remove ;;
    --refresh) MODE=refresh ;;
    --enduser)
        [ $# -ge 2 ] && [ -n "$2" ] || { warn "--enduser needs a folder"; exit 2; }
        NEW_ENDUSER=$2
        shift
        ;;
    -h | --help) usage; exit 0 ;;
    *) warn "unknown option '$1' (see --help)"; exit 2 ;;
    esac
    shift
done
case $MACHINE in '' | pm7500 | pmg3dt | pm7100) ;; *) warn "unknown machine '$MACHINE' (pm7500, pmg3dt, pm7100)"; exit 2 ;; esac
case $RAM in *[!0-9]*) warn "--ram needs a whole number of MB"; exit 2 ;; esac
[ -z "$NEW_ENDUSER" ] || [ "$MODE" = refresh ] || { warn "--enduser is only used with --refresh"; exit 2; }

# ------------------------------------------------------------------ package and state

VERSION_FILE=$PKG/VERSION.txt
if [ ! -r "$VERSION_FILE" ] || [ "$(head -n 1 "$VERSION_FILE")" != "$MARKER" ]; then
    ui_error "This is not a Copland Play package: $VERSION_FILE is missing or wrong."
    exit 1
fi
field() { sed -n "s/^$1=//p" "$VERSION_FILE" | head -n 1; }
ID=$(field id)
LABEL=$(field label)
case $ID in '' | . | .. | *[!A-Za-z0-9._-]*) ui_error "VERSION.txt has no usable package id."; exit 1 ;; esac

case ${XDG_DATA_HOME:-} in
/*) DATA=$XDG_DATA_HOME ;;
*)
    [ -n "${HOME:-}" ] || { ui_error "Neither XDG_DATA_HOME nor HOME is set."; exit 1; }
    DATA=$HOME/.local/share
    ;;
esac
BASE=$DATA/copland-play-package

edition() { if [ "$DEVELOPER" = 1 ]; then echo developer; else echo enduser; fi; }

# The base folder must be a real, separate folder before anything is made or removed in it.
base_ok() {
    real=$(readlink -m -- "$BASE")
    case $real in '' | /) return 1 ;; esac
    [ -z "${HOME:-}" ] || [ "$real" != "$(readlink -m -- "$HOME")" ] || return 1
    return 0
}

# inside_base PATH - PATH, with all links followed, is still inside the base folder
inside_base() {
    case $(readlink -m -- "$1") in
    "$(readlink -m -- "$BASE")"/*) return 0 ;;
    esac
    return 1
}

case $MODE in
version)
    say "Copland Play: $LABEL"
    say "package id:  $ID"
    say "packaged:    $(field packaged)"
    say "repository:  commit $(field repo_commit) (copland_play built from: $(field copland_play_source) files)"
    say "folder:      $PKG"
    testers=$(field testers)
    say "testers:     ${testers:-none}"
    skipped=$(field testers_enduser_skipped_ppc)
    [ -z "$skipped" ] || say "not on the end-user disks: $(shown_list "$skipped")"
    for m in pm7500 pmg3dt pm7100; do
        say "end-user $m: built $(field "enduser_${m}_built")"
        say "    patch files: $(field "enduser_${m}_patch_files")"
    done
    say "SHA-256:"
    sed -n 's/^sha256_\([^=]*\)=\(.*\)$/  \2  \1/p' "$VERSION_FILE"
    exit 0
    ;;
where)
    say "$BASE/$ID/$(edition)"
    exit 0
    ;;
remove)
    base_ok || { ui_error "Refusing to remove anything: the state folder '$BASE' looks wrong."; exit 1; }
    old=
    listing=
    busy=
    if [ -d "$BASE" ]; then
        for d in "$BASE"/*; do
            name=${d##*/}
            # only real folders named like a package id (date-time-hash), never links
            case $name in
            [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9]-*) ;;
            *) continue ;;
            esac
            case $name in *[!A-Za-z0-9._-]*) continue ;; esac
            [ -d "$d" ] && [ ! -L "$d" ] && [ "$name" != "$ID" ] || continue
            running=0
            for l in "$d"/*/*.lock; do
                [ -f "$l" ] || continue
                (flock -n 7) 7>>"$l" 2>/dev/null || running=1
            done
            if [ "$running" = 1 ]; then busy="$busy $name"; continue; fi
            size=$(du -sh -- "$d" 2>/dev/null | cut -f1)
            old="$old $name"
            listing="$listing
  $name  ($size)"
        done
    fi
    for name in $busy; do say "left alone, in use: $name"; done
    if [ -z "$old" ]; then
        say "No disks of older packages under $BASE."
        exit 0
    fi
    question="These are the disks and logs of older Copland Play packages in
$BASE:
$listing

Removing them cannot be undone. Changes you made on those disks are lost. Remove them?"
    if [ -t 0 ] && [ -t 1 ]; then
        UI=none
    elif [ "$UI" = none ]; then
        ui_error "Cannot ask for confirmation here. Run --remove-old-disks in a terminal."
        exit 2
    fi
    if ! ui_confirm "$question"; then
        say "Nothing removed."
        exit 0
    fi
    for name in $old; do
        rm -rf -- "${BASE:?}/${name:?}" && say "removed $name"
    done
    exit 0
    ;;
refresh)
    # relative to where the command was typed, before anything changes directory
    case $NEW_ENDUSER in '' | /*) ;; *) NEW_ENDUSER=$PWD/$NEW_ENDUSER ;; esac
    if [ -t 0 ] && [ -t 1 ]; then UI=none; fi
    if do_refresh "$NEW_ENDUSER"; then
        say "Nothing was changed."
        exit 0
    fi
    # only without a terminal: it failed and said why; go on to the chooser
    [ -n "${DISPLAY:-}" ] || exit 1
    MACHINE=
    ;;
esac

# ------------------------------------------------------------------ choose the Mac

if [ -z "${DISPLAY:-}" ]; then
    warn "DISPLAY is not set, so there is no screen to show the Mac on. Start this from your desktop."
    exit 2
fi
base_ok || { ui_error "The state folder '$BASE' looks wrong."; exit 1; }

if [ -z "$MACHINE" ]; then
    last=
    [ -f "$BASE/last_machine" ] && last=$(head -n 1 "$BASE/last_machine")
    case $last in pm7500 | pmg3dt | pm7100) ;; *) last=pm7500 ;; esac
    while :; do
        line=$LABEL
        [ "$DEVELOPER" = 1 ] && line="$line
Developer images: on"
        [ "$FRESH" = 1 ] && line="$line
Start over with a fresh disk: on"
        choice=$(ui_menu "$line" "$last" \
            pm7500 'Power Macintosh 7500/100' \
            pmg3dt 'Power Macintosh G3 (beige desktop)' \
            pm7100 'Power Macintosh 7100/80' \
            options 'Options…' \
            refresh 'Refresh the disks from the latest work…')
        rc=$?
        if [ "$rc" = 2 ]; then
            ui_error "There is no way to ask which Mac. Install kdialog or zenity, or use --machine."
            exit 2
        fi
        [ "$rc" = 0 ] || exit 0
        case $choice in
        options) ui_options ;;
        refresh) do_refresh ;; # comes back only when the package was not replaced
        pm7500 | pmg3dt | pm7100) MACHINE=$choice; break ;;
        *) exit 0 ;;
        esac
    done
fi

# ------------------------------------------------------------------ start

EDITION=$(edition)
ROOT=$PKG/payload/$EDITION
STATE=$BASE/$ID/$EDITION
PLAY=$STATE/copland-play # copland_play adds this level to XDG_DATA_HOME
IMG=$PLAY/$MACHINE.img
NUB=$PLAY/$MACHINE-nub.log

for f in "$PKG/payload/bin/copland_play" "$PKG/payload/bin/emu_slot.sh" "$ROOT/third_party/dingusppc/build/bin/dingusppc"; do
    [ -r "$f" ] || { ui_error "The package is incomplete: $f is missing."; exit 1; }
done

mkdir -p -- "$BASE" || { ui_error "Cannot create $BASE."; exit 1; }
for p in "$BASE/$ID" "$STATE" "$PLAY" "$STATE/logs" "$PLAY/$MACHINE" "$IMG" "$NUB" "$STATE/$MACHINE.lock" \
    "$BASE/last_machine"; do
    if [ -L "$p" ] && ! inside_base "$p"; then
        ui_error "Refusing to use $p: it is a link that leads out of $BASE."
        exit 1
    fi
done
mkdir -p -- "$STATE/logs" || { ui_error "Cannot create $STATE."; exit 1; }
say "$MACHINE" >"$BASE/last_machine"

# Two sessions on one disk would damage it. The emulator inherits the lock, so it lasts as long as it runs.
exec 7>>"$STATE/$MACHINE.lock"
if ! flock -n 7; then
    ui_error "This Mac is already running with this disk. Close its window first."
    exit 1
fi

# the end-user disks are built for a largest memory size
if [ "$EDITION" = enduser ] && [ -n "$RAM" ]; then
    max=$(field "maxram_$MACHINE")
    case $max in
    '' | *[!0-9]*) ;;
    *) [ "$RAM" -le "$max" ] || warn "this end-user disk was built for at most $max MB; with $RAM MB it may not work." ;;
    esac
fi

LOSS="Start over with a fresh disk?

Everything you changed on the $MACHINE disk ($EDITION edition) is lost. This cannot be undone."

# a fresh disk throws changes away: ask when the wish did not come from a typed command
if [ "$FRESH" = 1 ] && [ -e "$IMG" ] && { [ "$FRESH_FROM_DIALOG" = 1 ] || [ ! -t 0 ]; }; then
    ui_confirm "$LOSS" || exit 0
fi

if [ "$EDITION" = enduser ] && [ "$MACHINE" != pm7100 ] && { [ "$FRESH" = 1 ] || [ ! -e "$IMG" ]; }; then
    note='The first time with this disk the Mac restarts once by itself. Let it.'
    if [ -t 1 ]; then
        say "Copland Play: $note"
    elif command -v notify-send >/dev/null 2>&1; then
        notify-send "$TITLE" "$note" >/dev/null 2>&1 7>&-
    fi
fi

stamp=$(date +%Y%m%d_%H%M%S)
attempt=0
while :; do
    attempt=$((attempt + 1))
    nub_before=0
    [ -f "$NUB" ] && nub_before=$(($(wc -c <"$NUB")))

    set -- "$PKG/payload/bin/emu_slot.sh" -- "$PKG/payload/bin/copland_play" --machine "$MACHINE"
    [ -z "$RAM" ] || set -- "$@" --ram "$RAM"
    [ "$FRESH" = 0 ] || set -- "$@" --fresh
    [ "$SKIP" = 0 ] || set -- "$@" --skip-disk-check

    trap ':' INT TERM # copland_play ends the session itself; stay to report its status
    if [ -t 1 ]; then
        LOG=/dev/null
        COPLAND_REPO_ROOT=$ROOT XDG_DATA_HOME=$STATE sh "$@"
        rc=$?
    else
        LOG=$STATE/logs/${stamp}_$MACHINE.log
        [ "$attempt" = 1 ] || LOG=$STATE/logs/${stamp}_${MACHINE}_$attempt.log
        COPLAND_REPO_ROOT=$ROOT XDG_DATA_HOME=$STATE sh "$@" >"$LOG" 2>&1
        rc=$?
    fi
    trap - INT TERM

    nub_new=
    [ -f "$NUB" ] && nub_new=$(tail -c +$((nub_before + 1)) "$NUB")

    if [ "$rc" = 0 ]; then
        # copland_play ends with 0 also when the emulator was killed or crashed
        case $nub_new in
        *'emulator exited (status -1)'*)
            ui_error "The emulator stopped unexpectedly. See $PLAY/$MACHINE/emu_stderr.log and $NUB."
            exit 1
            ;;
        esac
        exit 0
    fi

    slot_line=$(grep '^emu_slot\.sh:' "$LOG" | grep -v '^emu_slot\.sh: slot [0-9]' | tail -n 1)
    case $rc in
    3) ui_error "Three emulators are already running. Close one and try again.${slot_line:+
$slot_line}"; exit 3 ;;
    4) ui_error "There is not enough free memory to start the Mac. Close some programs and try again.${slot_line:+
$slot_line}"; exit 4 ;;
    5 | 6) ui_error "${slot_line:-The emulator slot tool refused to start (exit $rc); its message is above.}"; exit "$rc" ;;
    esac

    # copland_play's disk check refused to boot
    refused=0
    case $nub_new in *'problem(s); not booting'*) refused=1 ;; esac
    if grep -q -e '^copland_play: the disk check found' -e '^copland_play: the disk check could not read' "$LOG"; then
        refused=1
    fi
    if [ "$refused" = 1 ]; then
        if [ -t 1 ]; then
            dev=
            [ "$DEVELOPER" = 0 ] || dev=' --developer'
            printf '\n' >&2
            warn "nothing was started. To go on, use one of:"
            printf '  "%s" --machine %s%s --skip-disk-check   (start anyway)\n' "$SELF" "$MACHINE" "$dev" >&2
            printf '  "%s" --machine %s%s --fresh             (fresh disk; your changes are lost)\n' "$SELF" "$MACHINE" "$dev" >&2
            exit "$rc"
        fi
        # (no angle brackets: kdialog would take them for markup)
        problems=$(grep -e '^  - ' -e '^copland_play: the disk check could not read' "$LOG" | head -n 12 | tr '<>' '()')
        action=$(ui_menu "The disk check found problems, so nothing was started:

$problems

The full list is in $LOG" cancel \
            skip 'Start anyway' \
            fresh 'Start over with a fresh disk' \
            cancel 'Cancel')
        chose=$?
        [ "$chose" = 0 ] || exit 0
        case $action in
        skip) SKIP=1 ;;
        fresh)
            ui_confirm "$LOSS" || exit 0
            FRESH=1
            ;;
        *) exit 0 ;;
        esac
        continue
    fi

    if [ -t 1 ]; then
        warn "the start failed (exit $rc). Logs: $NUB and $PLAY/$MACHINE/emu_stderr.log"
    else
        # copland_play's own message can stand above its banner in the log, so pick it out
        why=$(grep -e '^copland_play: ' -e '^emu_slot\.sh: [^s]' "$LOG" | grep -v 'session ended' | tail -n 4)
        ui_error "The start failed (exit $rc).

${why:-$(tail -n 8 "$LOG")}

The log is $LOG"
    fi
    exit "$rc"
done
