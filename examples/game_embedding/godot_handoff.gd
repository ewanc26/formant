# Reference Godot 4 GDScript showing how Formant PCM reaches an AudioStream.
# Both paths assume a small GDExtension wrapper exposing:
#   - formant_render_whole(text, lang_path, profile_text, sample_rate) -> PackedByteArray (PCM16 LE)
#   - formant_stream_start(text, lang_path, profile_text, sample_rate) -> StreamHandle
#   - formant_stream_read(handle, max_frames) -> PackedFloat32Array (mono [-1, 1])
extends Node

const SAMPLE_RATE := 44100
const CHUNK_FRAMES := 512 # ~11.6 ms at 44.1 kHz

# Path A: whole-buffer handoff via AudioStreamWAV (best for cached short barks).
func play_whole_buffer(player: AudioStreamPlayer, pcm16_bytes: PackedByteArray) -> void:
	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = SAMPLE_RATE
	wav.stereo = false
	# PackedByteArray is copied into the Resource; no external lifetime hazard.
	wav.data = pcm16_bytes
	player.stream = wav
	player.play()

# Path B: chunked streaming handoff via AudioStreamGenerator (zero-wait start).
var _stream_handle = null
var _playback: AudioStreamGeneratorPlayback = null

func start_streaming(player: AudioStreamPlayer, handle) -> void:
	var gen := AudioStreamGenerator.new()
	gen.mix_rate = SAMPLE_RATE
	# Keep ~100 ms buffer headroom so a slow frame does not starve the mixer.
	gen.buffer_length = 0.1
	player.stream = gen
	player.play()
	_stream_handle = handle
	_playback = player.get_stream_playback() as AudioStreamGeneratorPlayback
	_fill_available()

func _process(_delta: float) -> void:
	if _playback != null and _stream_handle != null:
		_fill_available()

func _fill_available() -> void:
	var available := _playback.get_frames_available()
	if available <= 0:
		return
	var scratch := PackedVector2Array()
	while available > 0 and _stream_handle != null:
		var take := mini(available, CHUNK_FRAMES)
		var mono: PackedFloat32Array = _stream_handle.read_frames(take)
		if mono.size() == 0:
			# End of utterance or producer stall (underrun): fill the remainder
			# with silence rather than repeating stale ring-buffer samples.
			scratch.resize(available)
			scratch.fill(Vector2.ZERO)
			_playback.push_buffer(scratch)
			if _stream_handle.is_done():
				_stream_handle = null
			return
		scratch.resize(mono.size())
		for i in range(mono.size()):
			var s := clampf(mono[i], -1.0, 1.0)
			scratch[i] = Vector2(s, s)
		_playback.push_buffer(scratch)
		available -= mono.size()
		if mono.size() < take:
			# Genuine underrun or final partial chunk: pad remaining slots
			# with silence so the mixer stays click-free.
			if available > 0:
				scratch.resize(available)
				scratch.fill(Vector2.ZERO)
				_playback.push_buffer(scratch)
			if _stream_handle.is_done():
				_stream_handle = null
			return
