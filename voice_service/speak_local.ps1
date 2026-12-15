# Windows PowerShell 5.1. UTF-8 base64 on stdin, raw s16le PCM on stdout.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$text = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String([Console]::ReadLine()))
$voice = New-Object System.Speech.Synthesis.SpeechSynthesizer
$memory = New-Object IO.MemoryStream
try {
    $cn = $voice.GetInstalledVoices() | Where-Object {
        $_.Enabled -and $_.VoiceInfo.Culture.Name -eq 'zh-CN'
    } | Select-Object -First 1
    if (-not $cn) { throw 'Install a zh-CN Windows desktop speech voice.' }
    $voice.SelectVoice($cn.VoiceInfo.Name)
    $format = [System.Speech.AudioFormat.SpeechAudioFormatInfo]::new(16000,
        [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
        [System.Speech.AudioFormat.AudioChannel]::Mono)
    $voice.SetOutputToAudioStream($memory, $format)
    $voice.Speak($text)
    $voice.SetOutputToNull()
    $memory.WriteTo([Console]::OpenStandardOutput())
} finally {
    $voice.Dispose()
    $memory.Dispose()
}
