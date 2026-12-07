/**
 * Datei        MonoOutput.h
 *
 * Zweck        Macht aus dem dekodierten Stereo-Signal ein Mono-Signal und
 *              gibt es auf beiden I2S-Kanälen aus (links = rechts = (L+R)/2).
 *
 *              Warum? Der MAX98357A spielt je nach Beschaltung seines Pins SD
 *              nur den linken, nur den rechten oder den Mittelwert beider
 *              Kanäle. Weil hier links und rechts gleich sind, ist der Ton bei
 *              jeder Beschaltung vollständig. Kommt ein Mono-Stream, wird
 *              jedes Sample einfach auf beide Kanäle verdoppelt.
 *
 *              Erwartet 16-Bit-Samples (das liefert der MP3-Decoder). Die
 *              I2S-Ausgabe wird immer mit 2 Kanälen betrieben, nur die
 *              Samplerate folgt dem Stream.
 *
 *              Kette im Sketch: Decoder -> VolumeStream -> MonoOutput -> I2SStream
 */
#pragma once
#include "AudioTools.h"

class MonoOutput : public AudioOutput
{
  public:
    explicit MonoOutput(AudioStream &out) : _out(out) {}

    /** Neue Samplerate / Kanalzahl vom Decoder: an I2S mit 2 Kanälen weitergeben. */
    void setAudioInfo(AudioInfo info) override
    {
      AudioOutput::setAudioInfo(info);
      _inChannels = info.channels > 0 ? info.channels : 2;
      AudioInfo o = info;
      o.channels        = 2;
      o.bits_per_sample = 16;
      _out.setAudioInfo(o);
#ifdef STREAM_DIAG
      Serial.printf("DIAG MonoOutput: %d Hz, %d Kanaele -> I2S %d Hz\n",
                    info.sample_rate, info.channels, _out.audioInfo().sample_rate);
#endif
    }

    size_t write(const uint8_t *data, size_t len) override
    {
      const int16_t *in  = (const int16_t *)data;
      size_t frames      = len / (2 * _inChannels);   // ganze Frames
      size_t i           = 0;

      while (i < frames)
      {
        // In Blöcken von CHUNK Frames umrechnen und ausgeben
        size_t n = frames - i;
        if (n > CHUNK) n = CHUNK;
        for (size_t k = 0; k < n; k++, i++)
        {
          int16_t m;
          if (_inChannels == 1)
          {
            m = in[i];
          }
          else
          {
            int32_t l = in[i * _inChannels];
            int32_t r = in[i * _inChannels + 1];
            m = (int16_t)((l + r) / 2);
          }
          _buf[2 * k]     = m;
          _buf[2 * k + 1] = m;
        }
        writeAll((const uint8_t *)_buf, n * 4);
      }
      return len;   // ein angefangener Frame am Ende (kommt beim Decoder nicht vor) entfällt
    }

    int availableForWrite() override { return _out.availableForWrite(); }

  private:
    static constexpr size_t CHUNK = 128;   // Frames je Block (512 Byte Puffer)

    /** Schreibt alles; I2S blockiert, bis im DMA-Puffer Platz ist. */
    void writeAll(const uint8_t *p, size_t len)
    {
      while (len > 0)
      {
        size_t w = _out.write(p, len);
        if (w == 0) return;   // Ausgabe gestoppt
        p   += w;
        len -= w;
      }
    }

    AudioStream &_out;
    int          _inChannels = 2;
    int16_t      _buf[CHUNK * 2];
};
