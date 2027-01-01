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
# Keep the encoded display on short lines. BananaOS scans each line with sed before starting bash.
printf %s '
@DISPLAY@' | base64 -d | gzip -dc >"$ui"
if [[ $(sha256sum "$ui" | cut -d ' ' -f 1) != @DISPLAY_SUM@ ]] || ! chmod 700 "$ui"; then
  log "damaged display, copy Okarina.sh again"
  if [[ -x $O/okarina-linux ]]; then
    LD_LIBRARY_PATH="$O/vulkan" "$O/okarina-linux" --message "Copy Okarina.sh to roms/3ds again."
  fi
  exit 1
fi
ui=${OKARINA_UI:-$ui}
# The installer and the player show the package version without the build hash.
export OKARINA_VERSION=${VERSION%% *}
# BananaOS has no LANG. The launcher language is independent of the game.
lang=$(cat "$O/launcher-language" 2>/dev/null)
case $lang in [0-4]) ;; *) lang=0 ;; esac
autostart=$(cat "$O/launcher-autostart" 2>/dev/null)
[[ $autostart == 1 ]] || autostart=0
words() { local values=("$@"); printf %s "${values[lang]}"; }
labels() {
  # Both display programs draw the numbered steps in the launcher language.
  export OKARINA_LANGUAGE=$lang
  back=$(words Back Zurück Retour Volver Indietro)
  exit_label=$(words Exit Verlassen Quitter Salir Esci)
  language_label="$(words Language Sprache Langue Idioma Lingua)  $(words English Deutsch Français Español Italiano)"
  time_format="$(words '%Y-%m-%d' '%d.%m.%Y' '%d/%m/%Y' '%d/%m/%Y' '%d/%m/%Y') %H:%M"
  options_label=$(words Options Optionen Options Opciones Opzioni)
  check_label=$(words 'Check installation' 'Installation prüfen' "Vérifier l'installation" 'Verificar instalación' 'Verifica installazione')
  cache_label=$(words 'Reset graphics cache' 'Grafik-Cache leeren' 'Vider le cache graphique' 'Borrar caché gráfica' 'Svuota cache grafica')
  cancel=$(words Cancel Abbrechen Annuler Cancelar Annulla)
  search=$(words 'Search again' 'Erneut suchen' 'Rechercher' 'Volver a buscar' 'Cerca di nuovo')
  play=$(words Play Spielen Jouer Jugar Gioca)
  resume_label=$(words Continue Fortsetzen Continuer Continuar Continua)
  remove=$(words Uninstall Deinstallieren Désinstaller Desinstalar Disinstalla)
  wait_hint=$(words 'Keep the device on' 'Gerät anlassen' 'Ne pas éteindre' 'No apagues la consola' 'Non spegnere')
  game_hint=$(words 'Use a decrypted .cci or .3ds in roms/3ds.' 'Entschlüsselte .cci oder .3ds nach roms/3ds kopieren.' 'Copiez un .cci ou .3ds déchiffré dans roms/3ds.' 'Copia un .cci o .3ds descifrado en roms/3ds.' 'Copia un .cci o .3ds decifrato in roms/3ds.')
  space=$(words 'Free space on the card and retry.' 'Speicher freigeben und neu starten.' 'Libérez de la place et réessayez.' 'Libera espacio y vuelve a intentar.' 'Libera spazio e riprova.')
  storage=$(words 'Cannot use the card. Check that it is connected and writable.' 'Kein Zugriff auf die Karte. Verbindung und Schreibschutz prüfen.' "Carte inaccessible. Vérifiez la connexion et les droits en écriture." 'Tarjeta no disponible. Comprueba la conexión y la escritura.' 'Scheda non disponibile. Controlla la connessione e la scrittura.')
  damaged=$(words 'Copy Okarina.sh to roms/3ds again.' 'Okarina.sh erneut nach roms/3ds kopieren.' 'Recopiez Okarina.sh dans roms/3ds.' 'Copia Okarina.sh de nuevo en roms/3ds.' 'Ricopia Okarina.sh in roms/3ds.')
  saved=$(words 'Your saves stay in' 'Spielstände bleiben in' 'Sauvegardes conservées dans' 'Partidas guardadas en' 'Salvataggi conservati in')
}
labels
group=$'\t'
danger=$'\t\t'
free_space() {
  local dir=$O/${builds[selected]} kb mb point=.
  [[ -d $dir && ! -L $dir ]] || dir=$O
  kb=$(df -Pk "$dir" 2>/dev/null | awk 'END {print $4}')
  [[ $kb =~ ^[0-9]+$ ]] || return
  mb=$((kb / 1024))
  if (( mb < 1024 )); then printf '%s MiB ' "$mb"
  else
    (( lang )) && point=,
    printf '%d%s%d GiB ' "$((mb/1024))" "$point" "$((mb%1024*10/1024))"
  fi
  words free frei libres libres liberi
}
latest_save() {
  # Only the selected build's in-game slots count, not system data or states.
  local dir=$O/${builds[selected]} file latest=
  [[ ! -L $dir && ! -L $dir/save && ! -L $dir/save/savedata ]] || return
  for file in "$dir"/save/savedata/save[0-9][0-9].bin; do
    [[ ! -L $file && -f $file && -s $file ]] || continue
    if [[ -z $latest || $file -nt $latest ]]; then latest=$file; fi
  done
  if [[ $latest ]]; then date -r "$latest" "+$time_format" 2>/dev/null; fi
}
ask() {
  # A replacement shelf script may be newer than the installed player.
  local installed heading last_save= space_left=
  if [[ -f $O/VERSION ]]; then read -r installed _ <"$O/VERSION"; fi
  heading="OKARINA${installed:+ $installed}   /   BananaOS"
  # A region selects the installed game's home screen. All other dialogs
  # show their own text, including the version before a package replacement.
  if [[ ${5:-} ]]; then last_save=$(latest_save); space_left=$(free_space); fi
  # Action names follow the order of the translated rows.
  choice=$(OKARINA_VERSION="$installed" OKARINA_REGION="${5:-}" \
    OKARINA_LAST_SAVE="$last_save" OKARINA_FREE_SPACE="$space_left" OKARINA_AUTOSTART="$autostart" \
    OKARINA_FOCUS="${6:-}" OKARINA_OPTIONS="${7:-0}" \
    "$ui" "$1" "$heading

$2" "$3" "${4:-wait}") || { log "display unavailable"; exit 1; }
}
fail() {
  log "$1"
  if [[ $mode != --install-only ]]; then ask back "$1" "$back"; fi
  exit 1
}
checker() {
  python3 -I - "$1" "$O" "$part" "$FILES" "${2:-}" <<'PYTHON'
@CHECK@
PYTHON
}
mode=${1:-}
mkdir -p "$O/logs" || fail "$storage"
if [[ -e $O/.okarina-repair ]]; then
  checker recover 2>>"$O/logs/install.log" || fail "$storage"
fi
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
${danger}$remove"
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
startup() {
  if [[ $mode == --install-only ]]; then cat >/dev/null
  else "$ui" startup "$1"; fi
}
stage() { "$ui" progress "$1" "$wait_hint"; }
available() {
  free=$(df -Pk "$O" | awk 'END {print $4}')
  [[ $free =~ ^[0-9]+$ ]] || return 1
  free=$((free / 1024))
}
root=$O
fresh=0
rm -rf "$part" "$O/.okarina-check" || fail "$storage"
# ASSUMPTION: 192 MiB covers allocation overhead, ELF and cold caches.
# Revisit if a cold start exceeds it (Plus, 2026-12-25: 5 MiB ELF,
# 118 MiB Mesa cache and 10 MiB vulkan.bin on the installed card).
need=$((@MIB@ + 192))
if ! complete; then
  fresh=1
  root=$part
  available || fail "$storage"
  (( free >= need )) || fail "$space

$(words Required Benötigt Requis Necesario Richiesti)  $need MiB
$(words Available Verfügbar Disponible Disponible Disponibili)  $free MiB"
  unpack | startup package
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
# Identify by header before offering Play. The full import still has to
# succeed before publishing the installation. Keep paths as array elements.
shopt -s nullglob
previous=$(cat "$O/launcher-game" 2>/dev/null)
[[ $previous == */* ]] && previous=
scan() {
  local path id detail
  games=()
  builds=()
  regions=()
  selected=0
  missing=$previous
  reason=
  invalid=
  for path in "$shelf"/*.[cC][cC][iI] "$shelf"/*.3[dD][sS]; do
    [[ -f $path ]] || continue
    if id=$("$root/okarina-import" id "$path" 2>"$tmp/error") &&
       [[ $id =~ ^[0-9a-f]{64}[[:space:]](USA|EUR|JPN)$ ]]; then
      if [[ ${path##*/} == "$previous" ]]; then selected=${#games[@]}; missing=; fi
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
  if (( !count )); then home=0; fi
}
# The recovery prompt can show two filenames. Keep the start and extension
# of each on screen. Bash on BananaOS counts bytes, so cut between UTF-8 characters.
short_name() {
  local LC_ALL=C name=${1//$'\n'/ }
  name=${name//$'\r'/ }
  if (( ${#name} <= 60 )); then printf %s "$name"; return; fi
  local left=29 right=$((${#name} - 28))
  while (( left > 0 )) && [[ ${name:left:1} == [$'\x80'-$'\xbf'] ]]; do ((--left)); done
  while [[ ${name:right:1} == [$'\x80'-$'\xbf'] ]]; do ((++right)); done
  printf '%s...%s' "${name:0:left}" "${name:right}"
}
restore_hint() {
  printf '%s\n%s\n%s\n\n%s' \
    "$(words 'Game missing or damaged.' 'Spiel fehlt oder ist beschädigt.' 'Jeu absent ou endommagé.' 'Juego ausente o dañado.' 'Gioco mancante o danneggiato.')" \
    "$(short_name "${1:-.cci / .3ds}")" \
    "$(words 'Restore your decrypted ROM in roms/3ds.' 'Entschlüsselte ROM wieder nach roms/3ds kopieren.' 'Remettez la ROM déchiffrée dans roms/3ds.' 'Restaura la ROM descifrada en roms/3ds.' 'Ripristina la ROM decifrata in roms/3ds.')" \
    "$(words 'Keep it on the card. Okarina reads the game directly from this file.' 'Die ROM muss auf der Karte bleiben. Okarina liest das Spiel direkt aus dieser Datei.' 'Gardez la ROM sur la carte. Okarina lit le jeu directement dans ce fichier.' 'Déjala en la tarjeta. Okarina lee el juego directamente de ese archivo.' 'Lasciala sulla scheda. Okarina legge il gioco direttamente dal file.')"
}
verify() {
  # Keep a staged update separate. Never run the installed helper to check itself.
  local part=$O/.okarina-check
  mkdir "$part" || return 17
  trap 'rm -rf "$O/.okarina-check"' EXIT
  unpack && checker "$@"
}
check_installation() {
  local action=check label=$check_label file status message problem repair
  repair=$(words Repair Reparieren Réparer Reparar Ripara)
  while true; do
    file=${games[selected]:-}
    if [[ $missing ]]; then file=$shelf/$missing; fi
    if ! available || [[ ! -w $O || ! -r $shelf || (-f $file && ! -r $file) ]]; then status=17
    elif (( free < need )); then status=16
    elif [[ ! -f $file ]]; then status=14
    else
      verify "$action" "$file" 2>>"$O/logs/install.log" | tee "$tmp/verify" | stage "$label"
      status=${PIPESTATUS[0]}
      # If the helper was killed, do not offer Play or Uninstall until
      # startup has restored every backup.
      if [[ -e $O/.okarina-repair ]]; then
        ask back "$(words 'Repair interrupted. Start Okarina again to restore the previous files.' 'Reparatur unterbrochen. Okarina erneut starten, um die bisherigen Dateien wiederherzustellen.' 'Réparation interrompue. Relancez Okarina pour restaurer les fichiers précédents.' 'Reparación interrumpida. Reinicia Okarina para restaurar los archivos anteriores.' 'Riparazione interrotta. Riavvia Okarina per ripristinare i file precedenti.')" "$back"
        exit 0
      fi
      if (( status == 14 )); then
        tail -n 1 "$tmp/verify" >>"$O/logs/install.log"
        grep -q 'the import could not be written' "$tmp/verify" && status=17
      fi
    fi
    case $status in
      0)
        if (( fresh )); then
          root=$O; fresh=0
          rm -rf "$part"
        fi
        if [[ $missing ]]; then scan; fi
        message=$(words 'Installation verified.' 'Installation geprüft.' 'Installation vérifiée.' 'Instalación verificada.' 'Installazione verificata.') ;;
      10|11|12)
        problem=
        if (( status != 11 )); then
          problem=$(words 'App files missing or damaged.' 'Programmdateien fehlen oder sind beschädigt.' "Fichiers de l’application absents ou endommagés." 'Archivos de la aplicación ausentes o dañados.' "File dell’app mancanti o danneggiati.")
        fi
        if (( status != 10 )); then
          problem="${problem:+$problem$'\n'}$(words 'Imported game data missing or damaged.' 'Importierte Spieldaten fehlen oder sind beschädigt.' 'Données importées absentes ou endommagées.' 'Datos importados ausentes o dañados.' 'Dati importati mancanti o danneggiati.')"
        fi
        ask cancel,repair "$problem

$(words 'Repair from Okarina.sh and your ROM? Saves and settings stay in place.' 'Mit Okarina.sh und der ROM reparieren? Spielstände und Einstellungen bleiben erhalten.' 'Réparer avec Okarina.sh et la ROM ? Sauvegardes et réglages conservés.' '¿Reparar con Okarina.sh y la ROM? Se conservan las partidas y los ajustes.' 'Riparare con Okarina.sh e la ROM? Salvataggi e impostazioni restano invariati.')" "$cancel
${danger}$repair"
        [[ $choice == repair ]] || return
        action=repair
        label=$repair
        continue ;;
      14)
        ask search,back "$(restore_hint "${file##*/}")" "$search
$back"
        [[ $choice == search ]] || return
        scan
        action=check
        label=$check_label
        continue ;;
      15) message=$(words 'Different version. Choose Install & Play to update.' 'Andere Version. Zum Aktualisieren Installieren + Spielen wählen.' 'Version différente. Sélectionnez Installer et jouer.' 'Versión diferente. Elige Instalar y jugar.' 'Versione diversa. Seleziona Installa e gioca.') ;;
      16) message=$space ;;
      2) message=$damaged ;;
      *) message=$storage ;;
    esac
    ask back "$message" "$back"
    return
  done
}
reset_cache() {
  local build=${builds[selected]} clear status
  clear=$(words Reset Leeren Vider Borrar Svuota)
  ask cancel,reset "$cache_label?

$(words 'The next start can take several minutes.' 'Der nächste Start kann mehrere Minuten dauern.' 'Le prochain démarrage peut prendre plusieurs minutes.' 'El próximo inicio puede tardar varios minutos.' 'Il prossimo avvio può richiedere diversi minuti.')" "$cancel
${danger}$clear"
  [[ $choice == reset ]] || return
  if [[ ! $build =~ ^[0-9a-f]{64}$ || -L $O/$build ]]; then ask back "$storage" "$back"; return; fi
  { rm -f "$O/$build"/{vulkan,vulkan-driver}.bin{,.tmp} && rm -rf "$O/$build/mesa-cache"; } |
    stage "$cache_label"
  status=${PIPESTATUS[0]}
  if (( status )); then ask back "$storage" "$back"
  else ask back "$(words 'Graphics cache cleared.' 'Grafik-Cache geleert.' 'Cache graphique vidé.' 'Caché gráfica borrada.' 'Cache grafica svuotata.')" "$back"; fi
}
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
    startup game
}
prepare_game() {
  local result detail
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
}
player_stage() {
  # The player probes both panels for state compatibility. Opening the
  # display at the same time can leave the progress dialog without DRM master.
  local line
  while IFS= read -r line; do
    if [[ $line == 'launcher: panels released' ]]; then stage "$1"; return; fi
  done
}
progress_menu() {
  local dir=$O/${builds[selected]} request=menu romfs= title actions bottom id label
  local busy previous=
  busy=$(words 'Checking progress' 'Prüfe Spielstände' 'Vérification des données' 'Verificando datos' 'Verifica dati')
  while true; do
    # The guest needs the verified RomFS range only for a state restore.
    if [[ $request == states:restore:* ]]; then
      prepare_game
      [[ $(sed -n 's/^dir=//p' "$tmp/import") == "$dir" ]] || fail "$storage"
      romfs=$(sed -n 's/^romfs=//p' "$tmp/import")
    fi
    OKARINA_REGION=${regions[selected]} LD_LIBRARY_PATH="$root/vulkan" "$root/okarina-linux" \
      --files "$dir" --libs "$root" --image code.elf --romfs "$romfs" --progress "$request" \
      2>&1 >"$tmp/progress" | tee -a "$O/logs/install.log" | player_stage "$busy"
    if [[ ${PIPESTATUS[0]} != 0 ]]; then ask back "$storage" "$back"; return; fi
    actions= bottom=
    {
      IFS= read -r title
      while IFS='|' read -r id label; do
        actions+=${actions:+,}$id
        bottom+=${bottom:+$'\n'}$label
      done
    } <"$tmp/progress"
    [[ $actions ]] || { ask back "$storage" "$back"; return; }
    ask "$actions" "${title//$'\t'/$'\n'}" "$bottom" wait "" "$previous"
    previous=
    case $choice in
      back|menu) [[ $request != menu ]] || return; previous=${request%%:*}; request=menu ;;
      home|none) return ;;
      *)
        if [[ $request == "$choice":* ]]; then previous=$request; fi
        request=$choice ;;
    esac
  done
}
slot_label() {
  local name=${1%.old}
  if [[ $name == quick ]]; then
    words Quick Schnellspeicher 'Sauvegarde rapide' 'Guardado rápido' 'Salvataggio rapido'
  else
    printf '%s %s' "$(words Slot Platz Emplacement Ranura Slot)" "${name#slot}"
  fi
}
# The row label and the thumbnail must refer to the same directory.
has_states() {
  local dir=$O/${builds[selected]}/states path latest= when found=1
  local LC_ALL=C
  state_hint=
  state_picture=
  [[ ! -L ${dir%/states} && ! -L $dir && -d $dir ]] || return 1
  for path in "$dir"/quick{,.old} "$dir"/slot[1-9]*; do
    [[ ${path##*/} =~ ^(quick|slot[1-9][0-9]?)(\.old)?$ && ! -L $path && -d $path ]] || continue
    found=0
    if [[ $path == *.old ]]; then
      [[ ! -e ${path%.old} && ! -L ${path%.old} && ! -L $path/OOT3DSST && -f $path/OOT3DSST ]] || continue
    fi
    [[ ! -L $path/guest.bin && -f $path/guest.bin && ! -L $path/renderer.bin && -f $path/renderer.bin ]] || continue
    if [[ -z $latest || $path -nt $latest ]]; then latest=$path; fi
  done
  if [[ $latest ]]; then
    state_picture=$latest/picture.ppm
    if when=$(date -r "$latest" "+$time_format" 2>/dev/null); then
      state_hint=$'\t'"$(slot_label "${latest##*/}")   /   $when"
    fi
  fi
  return "$found"
}
check_state() {
  if [[ $1 == preview ]]; then
    LD_LIBRARY_PATH="$root/vulkan" "$root/okarina-linux" --files "$dir" --libs "$root" \
      --image code.elf --romfs "" --check-state preview
    return
  fi
  LD_LIBRARY_PATH="$root/vulkan" "$root/okarina-linux" --files "$dir" --libs "$root" \
    --image code.elf --romfs "$romfs" --check-state "$1" 2>&1 >"$tmp/state" |
    tee -a "$O/logs/import-last.txt" |
    player_stage "$(words 'Checking state' 'Prüfe Speicherpunkt' 'Vérification de la sauvegarde' 'Verificando estado' 'Verifica stato')" >&2
  [[ ${PIPESTATUS[0]} == 0 ]] && cat "$tmp/state"
}
continue_game() {
  local dir=$O/${builds[selected]} romfs= token checked name saved identity slot when reason
  [[ ! -L $dir ]] || fail "$storage"
  token=$(check_state preview) || token=
  while [[ $token ]]; do
    IFS='|' read -r name saved identity <<<"$token"
    [[ $name =~ ^(quick|slot[1-9][0-9]?)(\.old)?$ && $saved =~ ^[0-9]+$ && $identity ]] || break
    slot=$(slot_label "$name")
    when=$(date -d "@$saved" "+$time_format")
    OKARINA_PREVIEW="$dir/states/$name/picture.ppm" ask continue,play,back \
      "${regions[selected]}   /   $slot   /   $when" "$resume_label
$play
$back"
    case $choice in
      play) [[ $romfs ]] && prepared=1; return 0 ;;
      continue) ;;
      *) return 1 ;;
    esac
    if [[ ! $romfs ]]; then
      prepare_game
      romfs=$(sed -n 's/^romfs=//p' "$tmp/import")
      [[ $romfs && $(sed -n 's/^dir=//p' "$tmp/import") == "$dir" ]] || fail "$storage"
      # Only load what the player saw. An older compatible state needs
      # its own confirmation, even when it is the only one available.
      checked=$(check_state latest) || checked=
      if [[ $checked != "$token" ]]; then
        [[ ${checked%%|*} != "$name" && $(check_state preview) == "$token" ]] || break
        token=$checked
        name=
        continue
      fi
    elif [[ $(check_state "$token") != "$token" ]]; then
      break
    fi
    resume=$name
    prepared=1
    return 0
  done
  if [[ $name ]]; then
    reason=$(words 'Cannot resume this state' 'Speicherpunkt nicht mehr verfügbar' 'Reprise impossible' 'No se puede continuar' 'Impossibile continuare')
  else
    reason=$(words 'No compatible state' 'Kein passender Speicherpunkt' 'Aucune sauvegarde compatible' 'No hay estados compatibles' 'Nessuno stato compatibile')
  fi
  ask play,back "$reason
$(words 'Check the game, resolution and saves.' 'Prüfe Spiel, Auflösung und Spielstände.' 'Vérifiez le jeu, la résolution et les sauvegardes.' 'Revisa el juego, la resolución y las partidas.' 'Verifica gioco, risoluzione e salvataggi.')" "$play
$back"
  [[ $choice == play ]] || return 1
  [[ $romfs ]] && prepared=1
  return 0
}
prepared=0
resume=
scan
home=0
options=0
auto=wait
if (( !fresh && count )) && [[ ${games[selected]##*/} == "$previous" ]]; then
  home=1
  if (( autostart )) && [[ $mode != --from-game ]]; then
    auto=auto
    updater check "$tmp/automatic" "$current" >/dev/null 2>"$tmp/check.log" &
  fi
fi
focus=
home_focus=
while true; do
  if (( count )); then rom=${games[selected]}; fi
  if (( home && !options )); then
    actions=play
    bottom=$play
    if has_states; then
      actions+=,continue
      bottom="$bottom
$resume_label$state_hint"
    elif [[ $home_focus == continue ]]; then
      home_focus=
    fi
    OKARINA_THUMBNAIL="$state_picture" ask "$actions,options,back" "" "$bottom
$options_label
$exit_label" "$auto" "${regions[selected]}" "$home_focus"
    case $choice in
      play) break ;;
      continue) home_focus=continue; auto=wait; continue_game && break; continue ;;
      options) home_focus=options; options=1; auto=wait; focus=; continue ;;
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
  state_picture=
  bottom=$language_label
  if [[ -f $O/VERSION || $previous ]]; then
    if (( options )); then
      if (( count > 1 )); then bottom=$group$bottom; fi
      actions+=,autostart,check
      if (( autostart )); then enabled=$(words On Ein Oui Sí Sì)
      else enabled=$(words Off Aus Non No No); fi
      bottom="$bottom
$(words 'Automatic start' Autostart 'Démarrage auto' 'Inicio automático' 'Avvio automatico')  $enabled
${group}$check_label"
      if (( !fresh )); then
        actions+=,updates
        bottom="$bottom
$(check_title)"
      fi
      if (( count )); then
        actions+=,reset,progress
        bottom="$bottom
$cache_label
$(words 'Saves & backups' 'Spielstände & Sicherungen' 'Sauvegardes et copies' 'Partidas y copias' 'Salvataggi e copie')"
      fi
      actions+=,uninstall
      bottom="$bottom
${group}$remove"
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
    display_name=$(short_name "${rom##*/}")
    title="$title

$display_name"
    if (( count > 1 )); then
      actions=game,$actions
      bottom="$(words Game Spiel Jeu Juego Gioco)  $((selected+1))/$count
$bottom"
    fi
    # Options selects a game. Back returns to the start screen or the ROM picker.
    if (( !options )); then
      if (( !fresh )) && has_states; then
        actions=continue,$actions
        bottom="$resume_label
$bottom"
      fi
      actions=play,$actions
      bottom="$action
$bottom"
    fi
  else
    title="$(words 'No compatible game found' 'Kein passendes Spiel gefunden' 'Aucun jeu compatible' 'No hay juego compatible' 'Nessun gioco compatibile')

$game_hint
USA / EUR / JPN

$(short_name "$invalid")
$(issue "$reason")"
  fi
  if [[ $missing ]]; then
    title="$(restore_hint "$missing")"
    if (( count )); then
      if (( !options )); then display_name="$play   $display_name"; fi
      title="$title

$display_name"
    fi
    actions=search,$actions
    bottom="$search
$bottom"
  fi
  if (( !fresh && !options )); then
    actions+=,updates
    bottom="$bottom
$(check_title)"
  fi
  actions+=,back
  if (( options )); then bottom=$bottom$'\n'$group$back
  else bottom=$bottom$'\n'$back; fi
  OKARINA_THUMBNAIL="$state_picture" ask "$actions" "$title" "$bottom" wait "" "$focus" "$options"
  step=1
  case $choice in
    prev-language|prev-game|prev-autostart) step=-1; choice=${choice#prev-} ;;
  esac
  focus=$choice
  case $choice in
    options) options=1; focus= ;;
    back) (( options )) || exit 0; options=0; focus=options ;;
    updates) update_menu manual ;;
    check) check_installation ;;
    reset) reset_cache ;;
    progress) progress_menu ;;
    search) scan; focus= ;;
    language) lang=$(((lang+step+5)%5)); labels; echo "$lang" >"$O/launcher-language" || fail "$space" ;;
    autostart) autostart=$((1-autostart)); echo "$autostart" >"$O/launcher-autostart" || fail "$space" ;;
    game) selected=$(((selected+step+count)%count)) ;;
    uninstall) (( options )) && uninstall ;;
    continue) auto=wait; continue_game && break ;;
    play) (( count )) && break; exit 0 ;;
    *) exit 0 ;;
  esac
done
if (( !prepared )); then prepare_game; fi
if (( fresh )); then
  publish | startup install
  result=("${PIPESTATUS[@]}")
  (( result[0] == 0 && result[1] == 0 )) || fail "$space"
fi
if [[ $previous != "${rom##*/}" ]]; then
  printf '%s\n' "${rom##*/}" >"$O/launcher-game" || fail "$space"
fi
# BananaOS looks up artwork by the script name without its extension.
shelf_icon() {
  local name=${self##*/} box=$shelf/media/box
  local base=$box/${name%.*}
  [[ ! -L $shelf/media && ! -L $box ]] || return 1
  [[ ! -e $base.png && ! -L $base.png && ! -e $base.jpg ]] || return 0
  "$O/okarina-import" icon "$rom" >"$tmp/icon.smdh" || return 1
  cat >"$tmp/icon.py" <<'PYICON' || return 1
@ICON@
PYICON
  mkdir -p "$box" || return 1
  python3 -I - "$tmp" "$base.png" <<'PYPNG'
@SHELF_ICON@
PYPNG
}
shelf_icon 2>>"$O/logs/install.log" || log "could not add the ROM icon to the shelf"
# Only a game started here can return to this launcher. A clean return
# request (app/linux/main.cpp) pauses automatic start for this visit only.
prepared_import=$(cat "$tmp/import") || fail "$space"
rm -rf "$tmp"
trap - EXIT
OKARINA_PREPARED="$prepared_import" OKARINA_HAS_LAUNCHER=1 sh "$O/run.sh" "$rom" "$resume"
status=$?
if (( status == 42 )); then exec bash "$self" --from-game; fi
exit "$status"
