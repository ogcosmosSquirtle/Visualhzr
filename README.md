# VISUALHZR — visualizador de áudio e medidor de loudness em tempo real

Plugin **VST3 / AU / LV2 / Standalone** (AAX preparado) para Windows, macOS e Linux.
A ideia é ser uma alternativa ao MiniMeters, com uma interface de instrumento de laboratório
(chassis + ecrã com feixe de fósforo), inspirada na praticidade do Re‑vision mas com
identidade visual própria.

> Nome provisório: **Visualhzr**. O nome, o fabricante e os códigos do plugin estão num só sítio
> (`CMakeLists.txt` → *Brand identity*), por isso mudar a marca demora um minuto.

![Visualhzr](docs/screenshots/main-cream.png)

---

## O que faz

| | |
|---|---|
| **Espaço de trabalho livre** | Cada ecrã, o painel de níveis e cada bloco de medição é um painel: arrasta-o (borda de cima, aparece ao passar o rato) para qualquer sítio, redimensiona por qualquer borda/canto, com encaixe magnético. Duplo clique na borda de cima maximiza. **+** adiciona quantos ecrãs quiseres (até repetidos) |
| **Páginas** | As abas do topo são páginas com disposições prontas: Overview, Master, Stereo, Spectral, **All (os 6 ecrãs ao mesmo tempo)** e Free. Cada página guarda a tua disposição |
| **Janelas flutuantes** | Qualquer painel pode ser destacado para uma janela **sem moldura**, em qualquer sítio do ecrã (até noutro monitor), sempre por cima (alfinete). Move-se pela barra que aparece ao passar o rato; redimensiona pelas bordas. Fecha (x) e o painel volta à página |
| **Grupos magnéticos** | Ao aproximar janelas destacadas (e a mini bar) as bordas atraem-se como **duas gotas de água**; ao tocarem fundem-se num grupo que se move junto. **Shift + arrastar** move só uma janela (para a tirar do grupo ou mudar a disposição) |
| **Gravar clips** | Botão **REC** em cada monitor (sempre visível nas janelas destacadas) e na barra de topo: grava o que o Visualhzr está a ouvir (DAW, sons do sistema ou entrada) para WAV 24-bit em `Música/Visualhzr Recordings`. No fim aparece um **clip que se arrasta diretamente para uma pista do DAW** |
| **Fonte de áudio** | DAW (a pista onde está), **Sons do sistema** (tudo o que o Windows reproduz, sem microfone) ou Entrada de áudio (Standalone). O Standalone **nunca** reproduz o som de entrada nas colunas |
| **6 ecrãs** | Osciloscópio com trigger (a forma de onda fica parada) · X‑Y/goniómetro com rasto de fósforo · Espectro (hover mostra Hz + nota musical + dB) · Espectrograma · Histórico de loudness vs alvo · Histórico de waveform com zonas de clip |
| **6 blocos de medição** | Momentary · Short‑term · Integrated (EBU R128 com gating) · True peak (oversampling 4×) · Dinâmica (PLR + LRA) · Correlação/largura |
| **Níveis** | Barras L/R com peak + RMS + hold + LEDs de clip, e barra de loudness com o alvo marcado |
| **Mini bar** | Faixa compacta, sempre por cima, que fica aberta mesmo com a janela do plugin fechada. Arrasta‑se e encaixa nos bordos do ecrã (estilo MiniMeters) |
| **Estética** | Estilo "sujo futurista": grão, riscos, cantos cortados, molduras HUD, riscas de perigo nos alertas — tudo regulável no editor de temas (Grit, Cut corners, HUD marks) |
| **Temas** | 13 presets: Grime (defeito), Rust, Lab Cream, Carbon, Phosphor, Amber, Arctic, Dusk, **Oscilloscope** (inspirado no Tektronix 453: alumínio escovado, azul Tek, CRT verde com grelha), **Fighter Jet** (cockpit: HUD verde, âmbar/vermelho de alerta, escada de inclinação no fundo), **Dolphin** (auto-rádio dos anos 90: plástico preto brilhante, números LCD de 7 segmentos, golfinho animado em standby), **Tower Boot** (arranque de consola Y2K: vidro fosco azul e torres de luz), Signal. Superfícies (metal escovado / plástico brilhante / vidro fosco), números LCD, grelha de osciloscópio, fundo e mascote reguláveis, editor de todas as cores, “**uma cor → tema completo**”, brilho, espessura do feixe, rasto de fósforo, arredondamento, scanlines CRT. Guardar / importar / exportar `.json`. O tema é **partilhado por todas as instâncias e por todos os plugins do futuro pack**, ao vivo |
| **Alvos de loudness** | Streaming −14 · Apple −16 · Loud master −9 · Club −7 · EBU R128 −23 · ATSC −24 · Mixing −18 · Custom. Todas as cores (verde/âmbar/vermelho) adaptam‑se ao alvo |

### Sempre ligado, sempre pronto
* O motor de medição corre **no thread de áudio, o tempo todo** — também com a janela fechada e com o plugin em *bypass*. Quando abres a janela, os valores já estão atualizados.
* Custo: **≈0,23 % de um core** (medido: 60 s de áudio estéreo 48 kHz em 135 ms).
* Interface: fundos, molduras e texturas renderizados uma vez e reutilizados; FFT só quando há um espectro visível; ritmo de frames por tempo (um ecrã de 144 Hz não custa 144 desenhos/s).
* A análise visual (FFT, etc.) só corre quando há algo visível, e uma só vez por frame mesmo com a janela principal e a mini bar abertas.
* **Standby automático**: após 0,4 s de silêncio os ecrãs abrandam (menos CPU) e **acordam no bloco de áudio seguinte**. Também deteta quando o DAW deixa de enviar áudio (“idle”).
* **Reset automático do integrado** sempre que carregas play no DAW (desligável).
* Zero latência, áudio 100 % intocado, suporta processamento em precisão dupla.

### Motor de contexto (“smart alerts”)
A linha de baixo diz-te **o que precisa de atenção agora**, e o bloco correspondente acende:
true peak acima do teto · problemas de fase · short‑term acima do alvo · integrado acima/abaixo do alvo ·
compressão excessiva (PLR baixo) · desequilíbrio L/R. Um clique leva-te ao ecrã que explica o problema.

### Intuitivo
* Clicar num bloco → abre o ecrã que o explica. Duplo clique → reset.
* Botão direito em qualquer ecrã → opções desse ecrã e “mostrar aqui” outro ecrã.
* Tooltips explicativos em tudo; guia rápido na primeira utilização.
* Freeze, janela redimensionável (guarda o tamanho), página "Lock layout" para não mover nada sem querer.
* Atalhos: `1‑6` páginas · `A` adicionar painel · `L` menu da página · `F` freeze · `R` reset · `M` mini bar · `T` tema · `G` definições · `H` guia · `D` diagnóstico · `Esc`.

### Precisão (verificado automaticamente — `tests/EngineTests.cpp`)
Casos de teste ao estilo EBU Tech 3341/3342 a 44.1, 48 e 96 kHz: seno 1 kHz −23 dBFS → −23.0 LUFS (±0.05),
gating absoluto/relativo, LRA 10.0 LU, true peak inter‑sample, correlação ±1, deteção de silêncio, entrada mono.
O VST3 passa o **pluginval no nível de rigor máximo (10)**, incluindo os testes do editor.

---

## Instalar (uso pessoal / teste)

### Opção A — descarregar do GitHub Actions (recomendado)
1. Põe este repositório no GitHub (privado serve). O workflow `.github/workflows/build.yml` compila
   automaticamente para **Windows, macOS (Apple Silicon + Intel) e Linux**, corre os testes e o pluginval.
2. Em *Actions* → último run → *Artifacts*, descarrega `Visualhzr-Windows`, `Visualhzr-macOS` ou `Visualhzr-Linux`.
3. Copia para a pasta de plugins:

| Sistema | Formato | Pasta |
|---|---|---|
| Windows | `Visualhzr.vst3` | `C:\Program Files\Common Files\VST3\` |
| macOS | `Visualhzr.component` (AU — Logic, GarageBand) | `~/Library/Audio/Plug-Ins/Components/` |
| macOS | `Visualhzr.vst3` | `~/Library/Audio/Plug-Ins/VST3/` |
| Linux | `Visualhzr.vst3` / `Visualhzr.lv2` | `~/.vst3/` / `~/.lv2/` |

No macOS, como os binários de teste não estão assinados, remove a quarentena uma vez:
```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Visualhzr.component ~/Library/Audio/Plug-Ins/VST3/Visualhzr.vst3
```

4. No DAW: re‑scan de plugins e insere o **Visualhzr** no **master** (ou em qualquer pista/bus).
   Ableton, FL Studio, Cubase, Studio One, Reaper, Bitwig (VST3) · Logic/GarageBand (AU) · Ardour (LV2).
   Pro Tools precisa de AAX (ver abaixo).

### Opção B — compilar localmente
Requisitos: CMake ≥ 3.22 e um compilador C++20 (Xcode no macOS, Visual Studio 2022 no Windows, GCC/Clang no Linux).
O JUCE 9 é descarregado automaticamente.
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```
```bash
cmake --build build --config Release --parallel
```
Os plugins ficam em `build/plugins/Visualhzr/Visualhzr_artefacts/Release/`. Com `-DSUITE_COPY_AFTER_BUILD=ON`
são copiados diretamente para as pastas do sistema.

Ferramentas de desenvolvimento (`-DSUITE_BUILD_TOOLS=ON`):
* `VisualhzrTests` — testes de precisão + benchmark de CPU. `VisualhzrTests ficheiro.wav ...` mede ficheiros.
* `Visualhzr Preview` — corre a interface com um sinal sintético (sem placa de som) e grava screenshots:
  `"Visualhzr Preview" --shot ecra.png --view 2 --theme Carbon --split --minibar`

### Testar em uso real
* **[TESTING.md](TESTING.md)** — plano de testes passo a passo (smoke test, precisão, tempo real, situações reais, particularidades de cada DAW).
* **Sinais de referência** — `tools/test-signals/make_test_signals.py` gera 8 WAV com valores esperados conhecidos ([EXPECTED.md](tools/test-signals/EXPECTED.md)); o CI publica-os prontos como artifact `Visualhzr-test-signals`.
* **Diagnóstico no plugin** — tecla **D** mostra um overlay com DAW, formato, sample rate, buffer, fps, custo da UI e carga DSP; **Definições → About → COPY DIAGNOSTICS** copia um relatório para colar no bug report.
* **Issues** — modelos prontos em português para *Bug* e *Ideia/melhoria*.
* **Releases** — `git tag v0.1.1 && git push --tags` publica automaticamente uma Release com os zips de Windows, macOS e Linux.

---

## Estrutura (pensada para o pack de plugins)

```
CMakeLists.txt              marca, formatos, JUCE, módulos partilhados
modules/suite_core/         ← partilhado por TODOS os plugins do pack
  theme/                    Theme (papéis de cor), ThemeManager (sincronizado entre instâncias/plugins)
  gui/                      LookAndFeel, fontes, widgets, desenho (feixe, ecrã CRT), editor de temas
  realtime/                 ring buffer lock-free, helpers atómicos, balística
resources/fonts/            JetBrains Mono (SIL OFL 1.1)
plugins/Visualhzr/Source/
  PluginProcessor.*         transparente, mede sempre (também em bypass), mini bar
  dsp/MeterEngine.*         thread de áudio: BS.1770-4 / R128, true peak, correlação, históricos
  dsp/VisualAnalyzer.*      thread de UI: FFT, balística, motor de contexto (alertas)
  ui/                       editor, 6 ecrãs, blocos, painéis, mini bar
tools/Preview/              app de preview/screenshots
tools/test-signals/         gerador de WAV de referência + valores esperados
tests/                      testes de medição
```
Um novo plugin do pack = nova pasta em `plugins/` que liga `suite_core`; herda automaticamente
temas, look & feel, fontes e o tema ativo do utilizador.

### Formato de tema (`.json`)
Guardado em `~/Library/Application Support/Visualhzr/Themes` (macOS), `%APPDATA%\Visualhzr\Themes` (Windows),
`~/.config/Visualhzr/Themes` (Linux). Cores por papel semântico (`chassis`, `screen`, `beam`, `accent`, `good`,
`warn`, `bad`, `meterLow/Mid/High`, …) + `glow`, `beamWidth`, `persistence`, `cornerRadius`, `scanlines`.
São ficheiros pequenos e partilháveis entre utilizadores.

---

## Do uso pessoal à distribuição comercial

| Passo | Notas |
|---|---|
| **Licença JUCE** | O JUCE é AGPLv3 *ou* licença comercial JUCE 9. Para vender em código fechado, escolhe o escalão comercial adequado em juce.com. |
| **VST3** | O SDK da Steinberg é agora MIT — sem contrato extra. Usar o logótipo VST tem regras próprias. |
| **macOS** | Conta Apple Developer: assinar (Developer ID) + notarizar; instalador `.pkg`. |
| **Windows** | Certificado de assinatura de código; instalador (Inno Setup / WiX). |
| **Pro Tools (AAX)** | Conta de developer Avid + SDK AAX (`-DSUITE_AAX_SDK_PATH=...`) + assinatura PACE/iLok. |
| **Licenciamento** | Ativação/serial (JUCE `juce_product_unlocking` ou serviço próprio) — idealmente partilhado pelo pack, em `suite_core`. |
| **Identidade** | Nome final, códigos de fabricante/plugin únicos (registar em Steinberg/Apple não é obrigatório mas os códigos não podem colidir). |

## Créditos
* Fonte: JetBrains Mono — SIL Open Font License 1.1 (`resources/fonts/OFL.txt`).
* Framework: JUCE 9.
* Inspiração de usabilidade: Re‑vision (ATRUM LAB) e MiniMeters. Nenhum asset, logótipo ou código destes produtos é usado.
