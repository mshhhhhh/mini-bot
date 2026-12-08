# 用 Windows 自带的中文语音(Huihui)生成机器人的内置语音，然后转成 C 头文件
# 用法：在 PowerShell 里运行  powershell -ExecutionPolicy Bypass -File gen_voice.ps1
# 想加新句子：在下面 $clips 里加一行，然后重新运行，再重新编译烧录
$ErrorActionPreference = 'Stop'
$clips = [ordered]@{
  'hello'   = @('你好', '你好，我是小机器人。')
  'hi'      = @('嗨', '嗨！')
  'happy'   = @('好开心', '好开心呀！')
  'what'    = @('叫我吗', '你在叫我吗？')
  'here'    = @('我在这', '我在这里！')
  'ok'      = @('好的', '好的！')
  'go'      = @('出发', '出发！')
  'love'    = @('喜欢你', '我喜欢你！')
  'sleepy'  = @('困了', '我有点困了。')
  'lowbat'  = @('没电了', '电量不足，请给我充电。')
  'startup' = @('启动', '系统启动完成。')
}
Add-Type -AssemblyName System.Speech
$dir = Join-Path $PSScriptRoot 'voices'
New-Item -ItemType Directory -Force $dir | Out-Null
$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)
$s = New-Object System.Speech.Synthesis.SpeechSynthesizer
$v = $s.GetInstalledVoices() | Where-Object { $_.VoiceInfo.Culture.Name -eq 'zh-CN' } | Select-Object -First 1
if (-not $v) { throw '没有找到中文语音，请在 Windows 设置-时间和语言-语音 中添加中文语音包' }
$s.SelectVoice($v.VoiceInfo.Name)
$s.Rate = 1
$manifest = @()
foreach ($k in $clips.Keys) {
  $title = $clips[$k][0]; $text = $clips[$k][1]
  $wav = Join-Path $dir "$k.wav"
  $s.SetOutputToWaveFile($wav, $fmt)
  $ssml = "<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='zh-CN'><prosody pitch='+25%'>$text</prosody></speak>"
  $s.SpeakSsml($ssml)
  $s.SetOutputToNull()
  $manifest += "$k`t$title"
  Write-Host "生成 $k : $text"
}
$s.Dispose()
[IO.File]::WriteAllLines((Join-Path $dir 'manifest.txt'), $manifest, (New-Object Text.UTF8Encoding($false)))
python (Join-Path $PSScriptRoot 'wav2header.py') $dir (Join-Path $PSScriptRoot '..\firmware\MiniBot\voice_clips.h')
