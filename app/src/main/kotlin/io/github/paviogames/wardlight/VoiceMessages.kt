package io.github.paviogames.wardlight

/**
 * The voice messages on the phones found in the world: each plays through
 * the game's own sound when its play is pressed (SharedIo voice_*), so it
 * mixes with the world and follows the volume setting.
 */
interface VoiceMessages {
    /** What is speaking: the press of [playVoice] it answers (0: nothing), and how far along it is. */
    data class State(val playing: Int = 0, val positionMs: Int = 0, val lengthMs: Int = 0)

    /** Whether voice/[name].ogg is there; without it the message shows as text. */
    fun hasVoice(name: String): Boolean

    /** How long it lasts, in seconds (0 if unknown). */
    fun voiceSeconds(name: String): Float

    /** Plays it, cutting off any other voice; returns the press, to match [State.playing]. */
    fun playVoice(name: String): Int

    fun stopVoice()

    fun voiceState(): State
}
