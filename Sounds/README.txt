Put .wav sound files here. Each build copies them to bin\<platform>\<config>\Sounds\
next to the exe, and the programs load them from there at startup. Any sound that
has no file falls back to the sound generated in code.

File names (add 2, 3, ... up to 9 for extra variants, e.g. explosion2.wav,
explosion3.wav; one is picked at random each time):

  Demolition
    countdown_beep.wav    short beep, played each time the charge lights blink
    explosion.wav         one charge going off (played once per charge, 20 ms apart)
    collapse_rumble.wav   rumble while the window falls (3-5 seconds works well)

  Swat
    grapple_clank.wav     metal hook hitting the window (played on each bounce,
                          quieter each time)

  Army
    tank_fire.wav         the tank's main gun firing
    impact_rumble.wav     rolling rumble after a shell hits (1-3 seconds); played
                          with explosion.wav pitched down for the bang
    rocket_launch.wav     whoosh of an MLRS rocket leaving its tube
    icbm_launch.wav       the ICBM's motor roaring into life (a few seconds)
    icbm_impact.wav       the warhead landing: a long, deep boom

Format: any normal WAV. 8/16/24/32-bit PCM or 32-bit float, mono or stereo,
any sample rate (it's converted to mono 44.1 kHz on load). Trim the silence
from the start of each file so it plays exactly when the event happens.

The programs also vary the pitch a little each time a sound plays.

Free sources (check each file's licence):
  freesound.org   filter by licence "Creative Commons 0" for no attribution needed
  pixabay.com/sound-effects   Pixabay content licence, free to use
