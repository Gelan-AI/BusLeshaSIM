"""Generate offline Russian announcements from the same route JSON as pack_world.py."""
import argparse
import json
from pathlib import Path
import re
import wave

from piper_tts import PiperVoice, SynthesisConfig


PHRASES = {
    "@next": "Следующая остановка.",
    "@arrival": "Остановка.",
    "@doors": "Осторожно, двери закрываются.",
    "@final": "Конечная остановка. Просьба освободить салон.",
    "@welcome": "Уважаемые пассажиры, во время движения держитесь за поручни.",
    "@police": "Водитель автобуса! Прижмитесь к краю дороги и остановитесь.",
}
ABBREVIATIONS = {
    "Ж/Д Вокзал": "Железнодорожный вокзал",
    "АБК": "а бэ ка",
    "АТС": "а тэ эс",
    "ГИДУВ": "Гиду́в",
    "ДК": "Дворец культуры",
    "ЗКПД": "зэ ка пэ дэ",
    "ЖКУ": "жэ ка у",
    "КХМ": "ка ха эм",
    "СШМНУ": "эс ша эм эн у",
    "СибГИУ": "Сиб ги у",
    "ТРЦ": "Торгово-развлекательный центр",
    "ТЦ": "Торговый центр",
    "КМС": "ка эм эс",
    "ЦВТИ": "цэ вэ тэ и",
    "6-й км": "Шестой километр",
    "7-й квартал": "Седьмой квартал",
    "8-й квартал": "Восьмой квартал",
    "18-й квартал": "Восемнадцатый квартал",
    "30-й квартал": "Тридцатый квартал",
    "1339": "тысяча триста тридцать девять",
    "103": "сто три",
    "14": "четырнадцать",
    "25": "двадцать пять",
    "31": "тридцать один",
    "36": "тридцать шесть",
    "53": "пятьдесят три",
    "70": "семьдесят",
    "1": "один",
    "8": "восемь",
}
SPOKEN_FORM = re.compile(r"(?<!\w)(?:" + "|".join(map(re.escape, ABBREVIATIONS)) + r")(?!\w)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("routes", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("assets", type=Path)
    args = parser.parse_args()
    routes = json.loads(args.routes.read_text(encoding="utf-8"))
    stops = sorted({stop["name"] for route in routes for stop in route["stops"]})
    phrases = PHRASES | {
        name: SPOKEN_FORM.sub(lambda match: ABBREVIATIONS[match[0]], name.replace("№", " номер "))
        .replace(" (", ", ").replace(")", "") + "."
        for name in stops
    }
    voice = PiperVoice.load(args.model)
    config = SynthesisConfig(length_scale=1.08, noise_scale=0.35, noise_w_scale=0.25,
                             volume=0.80, sentence_silence=0.25)
    args.assets.mkdir(parents=True, exist_ok=True)
    index = []
    for i, (key, spoken) in enumerate(phrases.items()):
        filename = f"voice-{i:02d}.wav"
        with wave.open(str(args.assets / filename), "wb") as track:
            voice.synthesize_wav(spoken, track, config)
            if track.getnchannels() != 1 or track.getframerate() != 22050 or track.getnframes() < 5000:
                raise ValueError(f"Invalid track: {key}")
            track.writeframes(b"\0\0" * (track.getframerate() // 8))
        index.append(f"{key}\t{filename}\n")
    (args.assets / "voice-index.tsv").write_text("".join(index), encoding="utf-8")
    print(f"{len(PHRASES)} announcements and {len(stops)} distinct stop names")


if __name__ == "__main__":
    main()
