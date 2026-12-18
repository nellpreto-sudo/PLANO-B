# Plano B

Plugin VST3 leve que analisa a tua mix em tempo real (Sub, Kick, Snare, Support, Prominence, Air, Splash) e compara-a com mixes de referência, ao estilo do REFFREY. Pensado para o Studio One / Fender Studio Pro no Windows (macOS também compila).

O áudio passa intacto. O plugin só analisa.

## Como usar
1. Põe o **Plano B** no master (ou no canal que queres medir), no fim da cadeia.
2. Escolhe uma referência no menu.
3. Toca a parte mais forte da música. Compara os níveis (vs. parte mais alta) e a frequência de pico. Os anéis são a referência, os círculos são a tua mix.
4. `HOLD` congela a medição. `RESET` limpa as médias.

## Instalar
1. Vai ao separador **Actions** do repositório, abre o último build verde e descarrega `PlanoB-Windows-VST3`.
2. Copia a pasta `Plano B.vst3` para `C:\Program Files\Common Files\VST3\`.
3. No Studio One: *Configurações > Localização > Plug-ins VST* e faz **Reanalisar**.

## Como cada parte é detetada
O plugin não mede "tudo o que toca". Cada parte só é medida quando o seu elemento aparece:

| Parte | Como é isolada |
|---|---|
| **Kick** | Onset na banda grave (< 130 Hz) e curto. Mede-se o que o hit **acrescentou** (janela do hit menos a janela antes e menos a cauda 150 ms depois), por isso um 808 por baixo não rouba o pico. Uma nota de 808 sem "click" não conta como kick. |
| **Sub** | Só em frames sem ataque de kick, com cauda sustentada (808). Kick sozinho não gera Sub. |
| **Snare** | Onset simultâneo em 150-450 Hz e acima de 2 kHz, com mais médios do que graves. |
| **Splash** | Onset acima de 6 kHz (hi-hats), ignorando o ruído de um snare. |
| **Support / Prominence / Air** | Mediana temporal do espectro: batidas curtas desaparecem, fica só o sustentado (voz, leads, pads). |

Na tabela, o LED de cada parte pisca quando ela acaba de ser detetada. Uma parte sem deteção recente desvanece e, passados 6 s, sai. `SENS` regula a sensibilidade dos onsets (mais alto = apanha batidas mais fracas).

## Notas de CPU
Uma FFT de 8192 pontos a cada 1024 amostras, mais duas ou três por batida detetada, feitas na thread da interface. A thread de áudio só copia amostras para uma FIFO sem bloqueios.

## Limites
- Não é o algoritmo do REFFREY, que separa stems. Aqui Kick e Snare são estimados por deteção de transientes, por isso um kick e um 808 exatamente sobrepostos continuam a ser difíceis de separar. Serve como guia, não como verdade.
- As referências foram lidas dos gráficos do REFFREY (24/11/2026), arredondadas.
- Não faz separação de stems (Demucs), por isso não replica os gráficos de "Drum/Bass/Vocal EQ".

## Teste do analisador (áudio sintético)
```
cmake -S . -B build -DPLANOB_TESTS=ON
cmake --build build --target AnalyzerTest
./build/AnalyzerTest_artefacts/Release/AnalyzerTest
```
Gera voz, kicks, 808, snare e hats e confirma que cada parte só aparece quando o seu elemento toca.

## Compilar localmente
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
