"""把 voices/*.wav (16kHz 16bit 单声道) 转成 voice_clips.h
用法: python wav2header.py <voices目录> <输出 .h>
"""
import sys, os, wave, struct

src, out = sys.argv[1], sys.argv[2]
items = []
with open(os.path.join(src, 'manifest.txt'), encoding='utf-8') as f:
    for line in f:
        line = line.strip()
        if line:
            name, title = line.split('\t')
            items.append((name, title))

def load(path):
    with wave.open(path, 'rb') as w:
        assert w.getframerate() == 16000 and w.getsampwidth() == 2 and w.getnchannels() == 1, path
        data = w.readframes(w.getnframes())
    s = list(struct.unpack('<%dh' % (len(data) // 2), data))
    # 去掉首尾静音
    th = 300
    a = next((i for i, v in enumerate(s) if abs(v) > th), 0)
    b = len(s) - next((i for i, v in enumerate(reversed(s)) if abs(v) > th), 0)
    s = s[max(0, a - 400):min(len(s), b + 800)]
    # 归一化到 -1dBFS 左右
    peak = max(1, max(abs(v) for v in s))
    g = 29000 / peak
    return [max(-32768, min(32767, int(v * g))) for v in s]

lines = ['// 自动生成，请勿手动编辑。重新生成: tools/gen_voice.ps1',
         '#pragma once', '#include <Arduino.h>', '',
         'struct VoiceClip { const char* name; const char* title; const int16_t* data; uint32_t samples; };', '']
total = 0
for name, title in items:
    s = load(os.path.join(src, name + '.wav'))
    total += len(s) * 2
    lines.append('static const int16_t VC_%s[%d] = {' % (name, len(s)))
    for i in range(0, len(s), 24):
        lines.append('  ' + ','.join(str(v) for v in s[i:i + 24]) + ',')
    lines.append('};')
lines.append('')
lines.append('static const VoiceClip VOICE_CLIPS[] = {')
for name, title in items:
    lines.append('  {"%s", "%s", VC_%s, sizeof(VC_%s) / 2},' % (name, title, name, name))
lines.append('};')
lines.append('static const size_t VOICE_CLIP_COUNT = sizeof(VOICE_CLIPS) / sizeof(VOICE_CLIPS[0]);')
with open(out, 'w', encoding='utf-8', newline='\n') as f:
    f.write('\n'.join(lines) + '\n')
print('写入 %s, %d 段语音, 共 %.1f KB' % (out, len(items), total / 1024))
