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

## Notas de CPU
Uma FFT de 8192 pontos a cada 2048 amostras, feita na thread da interface. A thread de áudio só copia amostras para uma FIFO sem bloqueios.

## Limites
- Não é o algoritmo proprietário do REFFREY. As partes são estimadas por heurística (Kick e Snare por detecção de transientes). Valores servem como guia, não como verdade.
- As referências foram lidas dos gráficos do REFFREY (24/11/2026), arredondadas.
- O plugin não faz separação de stems (Demucs), por isso não replica os gráficos de "Drum/Bass/Vocal EQ".

## Compilar localmente
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
