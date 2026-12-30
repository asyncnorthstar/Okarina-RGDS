# BananaOS runs this shelf entry with bash. package.sh embeds the display in
# this header so an incomplete archive can still explain how to recover.
O=${OKARINA_DIR:-/data/okarina}
CONF=${OKARINA_CONF:-/data/banana/systems.conf}
VERSION='@VERSION@'
SUM=@SUM@
SKIP=@SKIP@
FILES="@FILES@"
case "$SKIP" in
  '' | *[!0-9]*) echo "Okarina.sh: this is the template; tools/linux/package.sh makes the file"; exit 2 ;;
esac
self=$0
shelf=$(cd "$(dirname "$self")" && pwd) || exit 1
part=$O/.okarina-part
tmp=$(mktemp -d /tmp/okarina.XXXXXXXX) || exit 1
trap 'rm -rf "$tmp"' EXIT
log() {
  echo "Okarina.sh: $*" >&2
  if [[ -d $O/logs ]]; then
    echo "$(date '+%Y-%m-%d %H:%M:%S') Okarina.sh $VERSION: $*" >>"$O/logs/install.log"
  fi
}
ui=$tmp/display
printf %s '@DISPLAY@' | base64 -d | gzip -dc >"$ui"
if [[ $(sha256sum "$ui" | cut -d ' ' -f 1) != @DISPLAY_SUM@ ]] || ! chmod 700 "$ui"; then
  log "damaged display, copy Okarina.sh again"
  if [[ -x $O/okarina-linux ]]; then
    LD_LIBRARY_PATH="$O/vulkan" "$O/okarina-linux" --message "Copy Okarina.sh to roms/3ds again."
  fi
  exit 1
fi
ui=${OKARINA_UI:-$ui}
# BananaOS has no LANG. The launcher language is independent of the game.
lang=$(cat "$O/launcher-language" 2>/dev/null)
case $lang in [0-4]) ;; *) lang=0 ;; esac
autostart=$(cat "$O/launcher-autostart" 2>/dev/null)
[[ $autostart == 0 ]] || autostart=1
words() { local values=("$@"); printf %s "${values[lang]}"; }
labels() {
  # The player uses the launcher's language during graphics preparation.
  export OKARINA_LANGUAGE=$lang
  back=$(words Back Zurück Retour Volver Indietro)
  options_label=$(words Options Optionen Options Opciones Opzioni)
  play=$(words Play Spielen Jouer Jugar Gioca)
  remove=$(words Uninstall Deinstallieren Désinstaller Desinstalar Disinstalla)
  wait_hint=$(words 'Keep the device on' 'Gerät anlassen' 'Ne pas éteindre' 'No apagues la consola' 'Non spegnere')
  game_hint=$(words 'Use a decrypted .cci or .3ds in roms/3ds.' 'Entschlüsselte .cci oder .3ds nach roms/3ds kopieren.' 'Copiez un .cci ou .3ds déchiffré dans roms/3ds.' 'Copia un .cci o .3ds descifrado en roms/3ds.' 'Copia un .cci o .3ds decifrato in roms/3ds.')
  space=$(words 'Free space on the card and retry.' 'Speicher freigeben und neu starten.' 'Libérez de la place et réessayez.' 'Libera espacio y vuelve a intentar.' 'Libera spazio e riprova.')
  damaged=$(words 'Copy Okarina.sh to roms/3ds again.' 'Okarina.sh erneut nach roms/3ds kopieren.' 'Recopiez Okarina.sh dans roms/3ds.' 'Copia Okarina.sh de nuevo en roms/3ds.' 'Ricopia Okarina.sh in roms/3ds.')
  saved=$(words 'Your saves stay in' 'Spielstände bleiben in' 'Sauvegardes conservées dans' 'Partidas guardadas en' 'Salvataggi conservati in')
}
labels
latest_save() {
  # Only the selected build's in-game slots count, not system data or states.
  local dir=$O/${builds[selected]} file latest=
  [[ ! -L $dir && ! -L $dir/save && ! -L $dir/save/savedata ]] || return
  for file in "$dir"/save/savedata/save[0-9][0-9].bin; do
    [[ ! -L $file && -f $file && -s $file ]] || continue
    if [[ -z $latest || $file -nt $latest ]]; then latest=$file; fi
  done
  if [[ $latest ]]; then date -r "$latest" '+%Y-%m-%d %H:%M' 2>/dev/null; fi
}
ask() {
  # A replacement shelf script may be newer than the installed player.
  local installed heading last_save=
  if [[ -f $O/VERSION ]]; then read -r installed _ <"$O/VERSION"; fi
  heading="OKARINA${installed:+ $installed}   /   BananaOS"
  # A region selects the installed game's home screen. All other dialogs
  # show their own text, including the version before a package replacement.
  if [[ ${5:-} ]]; then last_save=$(latest_save); fi
  # Action names follow the order of the translated rows.
  choice=$(OKARINA_VERSION="$installed" OKARINA_REGION="${5:-}" \
    OKARINA_LAST_SAVE="$last_save" OKARINA_AUTOSTART="$autostart" \
    OKARINA_FOCUS="${6:-}" \
    "$ui" "$1" "$heading

$2" "$3" "${4:-wait}") || { log "display unavailable"; exit 1; }
}
fail() {
  log "$1"
  if [[ $mode != --install-only ]]; then ask back "$1" "$back"; fi
  exit 1
}
mode=${1:-}
mkdir -p "$O/logs" || fail "$space"
complete() {
  [[ $(cat "$O/VERSION" 2>/dev/null) == "$VERSION" ]] || return 1
  for f in $FILES; do [[ -f $O/$f ]] || return 1; done
}
payload() { tail -c +$((SKIP + 1)) "$self"; }
unpack() {
  if [[ $(payload | sha256sum | cut -d ' ' -f 1) != "$SUM" ]]; then
    log "damaged archive"
    return 2
  fi
  mkdir -p "$part" && payload | tar -xzf - -C "$part" || return 1
  for f in $FILES VERSION; do [[ -f $part/$f ]] || return 2; done
  [[ $(cat "$part/VERSION") == "$VERSION" ]] || { log "version does not match"; return 2; }
}
publish() {
  # VERSION last. An interrupted update must never launch a mixed set.
  sync
  rm -f "$O/VERSION" "$O/pick.sh" && sync || return 1
  mkdir -p "$O/vulkan" || return 1
  # Retire only the redundant files shipped by dual-player releases.
  rm -f "$O/vulkan/"{okarina-linux,libguest.so,0.vert.spv,0.frag.spv} || return 1
  for f in $FILES; do
    [[ $f == pick.sh ]] && continue
    mv -f "$part/$f" "$O/$f" || return 1
  done
  sync
  mv -f "$part/pick.sh" "$O/pick.sh" && sync && mv -f "$part/VERSION" "$O/VERSION" && sync || return 1
  rm -rf "$part"
  rm -f "$O/Install Okarina.sh" "$O/Uninstall Okarina.sh"
  log "installed"
}
uninstall() {
  # A second confirmation without moving the cursor must cancel.
  ask back,uninstall "$(words 'Uninstall Okarina?' 'Okarina deinstallieren?' 'Désinstaller Okarina ?' '¿Desinstalar Okarina?' 'Disinstallare Okarina?')

$saved
$O" "$back
$remove"
  [[ $choice != back ]] || return 0
  [[ $choice == uninstall ]] || exit 0
  # Restore only recorded changes from releases that registered a pick hook.
  if [[ -f $CONF.okarina-state ]]; then
    sh "$root/install.sh" --uninstall "$CONF" >>"$O/logs/install.log" 2>&1 ||
      fail "$remove: $CONF"
  fi
  for f in $FILES VERSION launcher-language launcher-autostart launcher-game launcher-skip; do
    rm -f "$O/$f" || fail "$remove: $f"
  done
  rmdir "$O/vulkan" 2>/dev/null || true
  log "uninstalled"
  ask back "$(words Uninstalled Deinstalliert Désinstallé Desinstalado Disinstallato)

$saved
$O" "$back"
  exit 0
}
# Put the display at the end of the pipe so the next KMS user waits for
# both the operation and the display to finish.
stage() {
  if [[ $mode == --install-only ]]; then cat >/dev/null
  else "$ui" progress "$1" "$wait_hint"; fi
}
root=$O
fresh=0
rm -rf "$part" || fail "$space"
if ! complete; then
  fresh=1
  root=$part
  # ASSUMPTION: 192 MiB covers allocation overhead, ELF and cold caches.
  # Revisit if a cold start exceeds it (Plus, 2026-12-25: 5 MiB ELF,
  # 118 MiB Mesa cache and 10 MiB vulkan.bin on the installed card).
  need=$((@MIB@ + 192))
  free=$(df -Pk "$O" | awk 'END {print $4}')
  [[ $free =~ ^[0-9]+$ ]] || fail "df: $O"
  free=$((free / 1024))
  (( free >= need )) || fail "$space

$(words Required Benötigt Requis Necesario Richiesti)  $need MiB
$(words Available Verfügbar Disponible Disponible Disponibili)  $free MiB"
  unpack | stage "1/5   $(words 'Checking Okarina.sh' 'Prüfe Okarina.sh' 'Vérification de Okarina.sh' 'Verificando Okarina.sh' 'Verifica Okarina.sh')"
  result=("${PIPESTATUS[@]}")
  if (( result[0] || result[1] )); then
    rm -rf "$part"
    (( result[0] == 2 )) && fail "$damaged"
    fail "$space"
  fi
  trap 'rm -rf "$tmp" "$part"' EXIT
fi
# Developer deployments install the package without opening either panel.
if [[ $mode == --install-only ]]; then
  if (( fresh )); then publish || fail "$space"; fi
  exit 0
fi
# A request from play.sh already names the dump. It cannot supply shell code.
if [[ -f $O/launch-once ]]; then
  IFS= read -r requested <"$O/launch-once"
  rm -f "$O/launch-once"
  [[ -f $requested && -f $O/VERSION && $fresh == 0 ]] || fail "$game_hint"
  rm -rf "$tmp"
  exec sh "$O/run.sh" "$requested"
fi
# The helper and its metadata live only in this launcher's private directory.
updater() {
  python3 -I - "$@" <<'PYTHON'
@UPDATE@
PYTHON
}
current=${VERSION%%-*}
current=${current%% *}
check_title() {
  words 'Check for updates' 'Updates suchen' 'Mises à jour' 'Buscar actualizaciones' 'Cerca aggiornamenti'
}
update_menu() {
  local result=$tmp/$1 tag size digest notes status free
  if [[ $1 == manual ]]; then
    rm -f "$result"
    updater check "$result" "$current" 2>>"$O/logs/install.log" | stage "GitHub   /   $(check_title)"
    if [[ ! -f $result ]]; then
      ask back "$(words 'Cannot check for updates.' 'Suche fehlgeschlagen.' 'Vérification impossible.' 'No se pudo verificar.' 'Verifica non riuscita.')" "$back"
      return
    fi
  fi
  [[ -f $result ]] || return
  { read -r tag size digest; IFS= read -r notes; } <"$result"
  if [[ $tag == current ]]; then
    if [[ $1 == manual ]]; then
      ask back "$(words 'Up to date' 'Aktuell' 'À jour' 'Al día' 'Aggiornato')" "$back"
    fi
    return
  fi
  if [[ $1 == automatic && $(cat "$O/launcher-skip" 2>/dev/null) == "$tag" ]]; then return; fi
  ask update,later,skip "$(words 'Update available' 'Update verfügbar' 'Mise à jour disponible' 'Actualización disponible' 'Aggiornamento disponibile')
$current -> $tag   ($(((size+1048575)/1048576)) MiB)

$notes" "$(words 'Update now' 'Jetzt aktualisieren' 'Mettre à jour' 'Actualizar' 'Aggiorna')
$(words Later Später 'Plus tard' Después Dopo)
$(words 'Skip version' 'Version auslassen' 'Ignorer la version' 'Saltar versión' 'Salta versione')"
  case $choice in
    skip) echo "$tag" >"$O/launcher-skip" || fail "$space"; return ;;
    back|later) return ;;
    update) ;;
    *) exit 0 ;;
  esac
  free=$(df -Pk "$shelf" | awk 'END {print $4}')
  if [[ ! $free =~ ^[0-9]+$ ]] || (( free*1024 < size + $(wc -c <"$self") + 256*1048576 )); then
    ask back "$space" "$back"
    return
  fi
  updater download "$result" "$self" 2>>"$O/logs/install.log" | stage "$(words Downloading Lade Téléchargement Descargando Scaricamento)   Okarina.sh   $tag"
  status=${PIPESTATUS[0]}
  if (( status )); then
    ask back "$(words 'Download failed.' 'Download fehlgeschlagen.' 'Échec du téléchargement.' 'Error de descarga.' 'Download fallito.')" "$back"
    return
  fi
  bash "$self" --install-only | stage "$(words Installing Installiere Installation Instalando Installazione)   $tag"
  status=${PIPESTATUS[0]}
  if (( status )); then
    mv -f "$self.bak" "$self" && bash "$self" --install-only || fail "$damaged"
    fail "$(words 'Update failed.' 'Update fehlgeschlagen.' 'Échec de la mise à jour.' 'Error al actualizar.' 'Aggiornamento fallito.')"
  fi
  rm -rf "$tmp"
  exec bash "$self"
}
# Identify by header before offering Play. The full import still has to
# succeed before publishing the installation. Keep paths as array elements.
games=()
builds=()
regions=()
selected=0
previous=$(cat "$O/launcher-game" 2>/dev/null)
# Translate the actionable part. The complete diagnostic stays in the log.
issue() {
  case $1 in
    "not Ocarina"*) words 'This is not Ocarina of Time 3D.' 'Das ist nicht Ocarina of Time 3D.' 'Ce jeu est différent.' 'El juego es otro.' 'Il gioco è diverso.' ;;
    "an encrypted"*) words 'Encrypted game file.' 'Datei ist verschlüsselt.' 'Fichier chiffré.' 'Archivo cifrado.' 'File cifrato.' ;;
    "a version"*) words 'Unsupported revision.' 'Unbekannte Spielversion.' 'Version incompatible.' 'Version incompatible.' 'Versione non supportata.' ;;
    "the dump is damaged"*|"the file is cut short"*) words 'Damaged or incomplete file.' 'Datei defekt oder unvollständig.' 'Fichier incomplet ou endommagé.' 'Archivo incompleto o dañado.' 'File incompleto o danneggiato.' ;;
    "the import could not be written"*) echo "$space" ;;
    *) printf '%s' "$1" ;;
  esac
}
reason=
invalid=
shopt -s nullglob
for path in "$shelf"/*.[cC][cC][iI] "$shelf"/*.3[dD][sS]; do
  [[ -f $path ]] || continue
  if id=$("$root/okarina-import" id "$path" 2>"$tmp/error"); then
    [[ ${path##*/} == "$previous" ]] && selected=${#games[@]}
    games+=("$path")
    builds+=("${id%% *}")
    regions+=("${id##* }")
  else
    detail=$(cat "$tmp/error")
    log "$detail"
    invalid=${path##*/}
    reason=${detail#"okarina: $path: "}
  fi
done
if [[ -z $invalid ]]; then
  for path in "$shelf"/*.[cC][iI][aA] "$shelf"/*.[cC][xX][iI]; do
    [[ -f $path ]] && invalid=${path##*/}
  done
fi
count=${#games[@]}
home=0
options=0
auto=wait
if (( !fresh && count )) && [[ ${games[selected]##*/} == "$previous" ]]; then
  home=1
  if (( autostart )); then
    auto=auto
    updater check "$tmp/automatic" "$current" >/dev/null 2>"$tmp/check.log" &
  fi
fi
focus=
while true; do
  if (( count )); then rom=${games[selected]}; fi
  if (( home && !options )); then
    ask play,options,back "" "$play
$options_label
$back" "$auto" "${regions[selected]}"
    case $choice in
      play) break ;;
      options) options=1; auto=wait; continue ;;
      none)
        [[ $auto == auto ]] || exit 0
        update_menu automatic
        # B dismisses an offer or a failed download without starting the game.
        if [[ $choice == back ]]; then auto=wait; continue; fi
        break ;;
      *) exit 0 ;;
    esac
  fi
  actions=language
  bottom="$(words Language Sprache Langue Idioma Lingua)"
  if [[ -f $O/VERSION ]]; then
    if (( options )); then
      actions+=,autostart,uninstall
      if (( autostart )); then enabled=$(words On Ein Oui Sí Sì)
      else enabled=$(words Off Aus Non No No); fi
      bottom="$bottom
$(words 'Automatic start' Autostart 'Démarrage auto' 'Inicio automático' 'Avvio automatico')  $enabled
$remove"
    else
      actions+=,options
      bottom="$bottom
$options_label"
    fi
  fi
  if (( count )); then
    title="Ocarina of Time 3D  /  ${regions[selected]}"
    action=$play
    if (( fresh )); then
      action=$(words 'Install & Play' 'Installieren + Spielen' 'Installer et jouer' 'Instalar y jugar' 'Installa e gioca')
      title="$title

$(words 'Preparing graphics can take several minutes. Okarina saves them for faster starts.' 'Die Grafikvorbereitung kann mehrere Minuten dauern. Okarina speichert das Ergebnis für schnellere Starts.' 'La préparation graphique peut prendre plusieurs minutes. Okarina conserve le résultat pour démarrer plus vite.' 'Preparar los gráficos puede tardar varios minutos. Okarina los guarda para iniciar más rápido.' 'Preparare la grafica può richiedere alcuni minuti. Okarina salva il risultato per avvii più rapidi.')"
      old=$(cat "$O/VERSION" 2>/dev/null)
      if [[ $old && $old != "$VERSION" ]]; then
        title="$title

$(words 'Replace version' 'Version ersetzen' 'Remplacer la version' 'Cambiar versión' 'Sostituisci versione')
${old%% *} -> ${VERSION%% *}"
      fi
    fi
    title="$title

${rom##*/}"
    if (( count > 1 )); then
      actions=game,$actions
      bottom="$(words Game Spiel Jeu Juego Gioco)  $((selected+1))/$count
$bottom"
    fi
    actions=play,$actions
    bottom="$action
$bottom"
  else
    title="$(words 'No compatible game found' 'Kein passendes Spiel gefunden' 'Aucun jeu compatible' 'No hay juego compatible' 'Nessun gioco compatibile')

$game_hint
USA / EUR / JPN

${invalid:0:72}
$(issue "$reason")"
  fi
  if (( !fresh )); then
    actions+=,updates
    bottom="$bottom
$(check_title)"
  fi
  actions+=,back
  bottom="$bottom
$back"
  ask "$actions" "$title" "$bottom" wait "" "$focus"
  focus=$choice
  case $choice in
    options) options=1; focus= ;;
    back) (( options )) || exit 0; options=0; focus= ;;
    updates) update_menu manual ;;
    language) lang=$(((lang+1)%5)); labels; echo "$lang" >"$O/launcher-language" || fail "$space" ;;
    autostart) autostart=$((1-autostart)); echo "$autostart" >"$O/launcher-autostart" || fail "$space" ;;
    game) selected=$(((selected+1)%count)) ;;
    uninstall) (( options )) && uninstall ;;
    play) (( count )) && break; exit 0 ;;
    *) exit 0 ;;
  esac
done
check_game() {
  # A cache hit can finish before the display opens. On exFAT even
  # a reused ELF needs the full ROM check. Forward its progress and
  # show activity if the first line takes a while to arrive.
  local first=
  if (( !fresh )) && IFS= read -r -t 0.25 first; then
    [[ $first == 'import: reused '* ]] && return 0
    first+=$'\n'
  fi
  { printf '%s' "$first"; cat; } |
    stage "2/5   $(words 'Checking game' 'Prüfe Spiel' 'Vérification du jeu' 'Verificando juego' 'Verifica gioco')"
}
"$root/okarina-import" prepare "$rom" "$O" 2>&1 >"$tmp/import" |
  tee "$O/logs/import-last.txt" |
  check_game
result=("${PIPESTATUS[@]}")
if (( result[0] || result[1] || result[2] )); then
  detail=$(tail -n 1 "$O/logs/import-last.txt")
  log "$detail"
  fail "$(issue "${detail#"okarina: $rom: "}")

$game_hint"
fi
if (( fresh )); then
  publish | stage "3/5   $(words 'Installing Okarina' 'Installiere Okarina' 'Installation de Okarina' 'Instalando Okarina' 'Installazione di Okarina')"
  result=("${PIPESTATUS[@]}")
  (( result[0] == 0 && result[1] == 0 )) || fail "$space"
fi
if [[ $previous != "${rom##*/}" ]]; then
  printf '%s\n' "${rom##*/}" >"$O/launcher-game" || fail "$space"
fi
# Pass the verified import directly to the player. Clean temporary files
# before exec, which does not run the shell's EXIT trap.
OKARINA_PREPARED=$(cat "$tmp/import") || fail "$space"
export OKARINA_PREPARED
export OKARINA_VERSION=${VERSION%% *}
rm -rf "$tmp"
exec sh "$O/run.sh" "$rom"
