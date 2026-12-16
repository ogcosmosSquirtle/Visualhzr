# Sinais de teste — valores esperados

Gerados por `make_test_signals.py` (48 kHz, 16-bit, estéreo). Importa para uma pista do DAW,
põe o Visualhzr nessa pista (ou no master, com tudo o resto mudo) e compara.
Tolerâncias normais: **±0.2 LU** em loudness, **±0.3 dB** em true peak.
Os valores abaixo foram medidos pelo próprio motor do Visualhzr (`VisualhzrTests <ficheiros>.wav`).

> ⚠️ **Baixa o volume dos monitores** antes do ficheiro 02 (tom agudo de 12 kHz muito alto) e do 06 (ruído muito alto).

| Ficheiro | O que deves ver |
|---|---|
| `01_sine-1k_-23dBFS` | Momentary, Short-term e Integrated = **-23.0 LUFS**. True peak -23.0. Correlação +1.00. É o teste de calibração da norma EBU. |
| `02_intersample-peak` | **True peak ≈ -0.4 dBTP** (o tom estável está em -0.50; o arranque abrupto do ficheiro tem um sobrepico real de +0.1) enquanto o *sample peak* (barras L/R) fica em **-3.5 dBFS**. O alerta **True peak** tem de disparar (teto -1.0), embora nenhuma amostra passe -1. Loudness ≈ +2.9 LUFS (é um tom de 12 kHz, a ponderação K realça agudos). |
| `03_anti-phase` | Correlação **-1.00**, bloco Correlation a vermelho, alerta **Phase** em menos de 0,5 s, X-Y com uma linha horizontal (eixo S), width 100 %. |
| `04_left-only` | Alerta **Only left channel** (vermelho). X-Y: linha na diagonal **L**. Barra R vazia. Correlação **0.00** (indefinida com um canal mudo). I ≈ -15.9 LUFS. |
| `05_silence-and-bursts` | Alterna 2 s de silêncio digital com 1 s de ruído rosa. Em silêncio: LED "standby" e ecrãs em repouso. No início de cada rajada os medidores reagem **imediatamente** (sem atraso visível). |
| `06_loud-limited` | Short-term ≈ **-7.8 LUFS**, I ≈ -7.7, TP ≈ -2.0, **PLR ≈ 5.7**. Com o alvo *Streaming* (-14): alerta **Short-term +6 LU** ao fim de ~2 s e alerta **PLR** ao fim de ~20 s. Com o alvo *Club* (-7): fica verde. |
| `07_log-sweep-20-20k` | No **Spectrum** o pico desloca-se suavemente dos 20 Hz aos 20 kHz em 12 s; no **Spectro** desenha uma curva. Passar o rato no pico mostra a frequência e a nota musical. |
| `08_gating` | 10 s a -36, 20 s a -23, 10 s a -36 → **Integrated = -23.1 LUFS** (as partes baixas são ignoradas pelo gating relativo). LRA ≈ 13 LU. |

Teste extra de reset automático: põe o cursor no início, play, deixa medir uns segundos, stop, volta a play —
o Integrated e o relógio do bloco Integrated recomeçam do zero (com *auto-reset* ligado na linha de baixo).
