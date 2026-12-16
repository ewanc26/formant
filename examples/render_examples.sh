#!/bin/sh
# Renders the example utterances in this folder with the formant CLI.
# Output goes to examples/out/ (gitignored): audio is generated, not committed.
#   FORMANT=path/to/formant sh examples/render_examples.sh
set -eu

here=$(cd "$(dirname "$0")" && pwd)
bin=${FORMANT:-$here/../build/formant}
out=$here/out
mkdir -p "$out"

render() {
    name=$1
    shift
    "$bin" "$@" --output "$out/$name.wav"
    echo "rendered $out/$name.wav"
}

# Speech from text, with the default voice.
render hello --text "Hello, world."

# Phonemes spoken one after another, from the bracketed phoneme list.
render vowels --phonemes "[ee i e a aa or oo]"
render consonant-pairs --phonemes "[p a t a k a]"
render voiced-pairs --phonemes "[b a d a g a]"
render fricatives --phonemes "[s a sh a f a th a]"

# One phrase in each voice preset.
for voice in neutral alto bass child robot whisper; do
    render "voice-$voice" --text "The quick brown fox." --voice "$voice"
done

# Other languages, each read by its own front end.
render lang-es --lang es --text "Son las tres y media. Cuesta 21 euros el 15/03/2026."
render lang-it --lang it --text "Sono le 14:30 e costa 12 euro, il 15/03/2026."
render lang-cy --lang cy --text "Y trydydd o Fai 2023."
render lang-ga --lang ga --text "An chéad lá de Mhárta, a trí a chlog."
render lang-gd --lang gd --text "Tha e trì uairean."

# Each sound on its own, matching the mouth gallery (sounds/<symbol>.wav).
mkdir -p "$out/sounds"
for sound in $(awk '$1 == "vowel" || $1 == "cons" { print $2 }' "$here/gallery/mouth_gestures.txt"); do
    "$bin" --phonemes "[$sound]" --output "$out/sounds/$sound.wav" >/dev/null 2>&1
done
echo "rendered $(ls "$out/sounds" | wc -l | tr -d ' ') single sounds in $out/sounds"

# IPA and a built-in song.
render ipa-hello --ipa "ˈhəˈloʊ"
render song-twinkle --song twinkle
