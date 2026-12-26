# FlipDot-Module

Ein Flipdot ist ein kleines Plättchen mit einem Dauermagneten. Es zeigt je nach
Lage eine farbige oder eine schwarze Seite. Um es zu drehen, braucht es keinen
Dauerstrom, sondern nur einen kurzen Stromstoß in der richtigen Richtung.
Danach hält es die Lage von selbst.

Diese Seite erklärt das Prinzip und die Matrix. Die Besonderheiten der
Brose-Module stehen in [Brose](BROSE.md), die Belegung des 60-Pin-Steckers in
[60-Pin-Stecker](PINOUT.md).

## So flippt ein Dot

Unter dem Plättchen sitzt eine Spule mit Eisenkern. Ein Strompuls magnetisiert
den Kern. Das Feld übt ein Drehmoment auf den Magneten im Plättchen aus und
dreht es durch die Rastposition. Die Remanenz des Kerns und die mechanische
Rastung halten es danach in der neuen Lage. Ein Puls mit umgekehrter Polarität
dreht es zurück.[^radow-basics]

Zum Setzen und Zurücksetzen gehört also immer ein Stromfluss in
entgegengesetzter Richtung. Dauerhaft bestromt werden die Spulen nicht.

## Warum die Matrix Dioden braucht

Die Dots sind in Zeilen und Spalten verschaltet. Eine Spule leitet in beide
Richtungen. Ohne weitere Maßnahmen würde der Strom über benachbarte Spulen
quer durch die Matrix fließen und mehrere Dots gleichzeitig erreichen.

Brose-Module verwenden deshalb pro Dot zwei Dioden und getrennte Anschlüsse
für Setzen und Zurücksetzen einer Zeile:

- **Setzen:** Die Spalte wird auf `VS` gelegt, die Zeilenleitung `Reset` zieht
  nach Masse. Der Strom fließt durch eine Diode und die Spule.
- **Zurücksetzen:** Die Spalte wird nach Masse gezogen, die Zeilenleitung
  `Set` liegt auf `VS`. Der Strom fließt auf dem anderen Weg durch die Spule.

So bleibt der Strom auf genau einem Dot. Das ist auch der Grund, warum in einer
Brose-Kette immer nur ein Dot gleichzeitig angesteuert wird.[^radow-matrix][^fingers-matrix]

## Spannung, Strom und Flippdauer

Die Spule ist ein Widerstand mit Induktivität. Der Strom steigt deshalb nicht
schlagartig an, sondern mit einer Zeitkonstanten von grob `L / R`. Der Puls
muss lang genug sein, um den Kern genügend stark umzumagnetisieren und den Dot
aus seiner Rastposition zu bewegen.

Drei Grenzen sind wichtig:

1. **Zu wenig Spannung oder Strom:** Der Dot flippt gar nicht oder nur
   manchmal.
2. **Zu kurz:** Es reicht nur für eine unvollständige Drehung. Solche Dots
   sehen falsch aus, klemmen oder fallen später zurück.
3. **Zu lang oder dauerhaft:** Spule und Treiber werden heiß. Das kann beide
   beschädigen. Auch heftige Stöße am mechanischen Anschlag kosten Lebensdauer.

Eine höhere Spannung lässt den Strom schneller ansteigen. Dadurch kann der Puls
kürzer werden. Die mechanische Bewegung wird dadurch aber nicht beliebig
schnell.

## Wie schnell ist ein Flipdot?

Hier muss man drei Zeitangaben auseinanderhalten:

| Zeit | Was sie bedeutet | Typische Größenordnung |
| --- | --- | --- |
| Magnetisierungspuls | Zeit, in der die Spule bestromt werden muss | einige 100 µs bis etwa 1 ms |
| Elektrische Ansteuerung | Zeit, ein Pixel zu adressieren und den Puls auszugeben | hängt von Treiber, Puls und Firmware ab |
| Mechanische Bewegung | Zeit, bis das Plättchen wirklich in der neuen Lage ankommt | viele Millisekunden bis Zehntelsekunden |

An einem vergleichbaren Bus-Flipdot wurden bei 24 V etwa 500 µs und bei 12 V
etwa 1 ms gemessen. Die mechanische Bewegung dauerte in diesem Versuch etwa
60 bis 70 ms. Das ist keine Garantie für jedes Brose-Modul, zeigt aber das
Verhältnis: Der elektrische Puls ist viel kürzer als die sichtbare Bewegung.[^mike-flipdot]

Deshalb bedeutet eine Einstellung von zum Beispiel 2000 Pixeln pro Sekunde
nicht, dass jeder einzelne Dot 2000 Mal pro Sekunde physisch flippt. Es bedeutet
nur, dass die Ansteuerung 2000 Pulse pro Sekunde an verschiedene Dots ausgeben
kann.

## Was beim ersten Test wichtig ist

- Die Spannung und den Strom begrenzen. Bei BROSE-Modulen ist `VS` üblicherweise
  auf etwa 350 bis 400 mA zu begrenzen.
- Mit einem langen, sicheren Puls beginnen und erst dann kürzen.
- Setzen und Zurücksetzen getrennt testen. Auch die Einbaulage kann einen
  Unterschied machen.
- Keinen Dot dauerhaft bestromen und nicht mehrere Dots einer BROSE-Kette
  gleichzeitig ansteuern.
- Wenn ein Dot nicht flippt: zuerst Spannung, Strom, Puls und Mechanik
  prüfen, nicht einfach die Spannung erhöhen.

[^radow-basics]: Rainer Radow: [Flip-Dot Basics](https://radow.org/flip-dot-en.php). Aufbau, Spulen, Remanenz und Matrix, abgerufen am 25.12.2026.
[^radow-matrix]: Rainer Radow: [Aufbau der BROSE-Module und Matrix mit Doppeldioden](https://radow.org/flip-dot-en.php), abgerufen am 25.12.2026.
[^fingers-matrix]: Fingers Wiki: [FlipDot, Verschaltung und FP2800](https://www.fingers-welt.de/wiki/index.php/FlipDot), abgerufen am 25.12.2026.
[^mike-flipdot]: Mike Harrison: [Flipdots deep-dive](https://www.youtube.com/watch?v=u26N-pQY2U4), Messungen ab etwa 12:30 min. Zusammenfassung bei [Hackaday](https://hackaday.com/2023/03/03/a-close-look-at-how-flip-dot-displays-really-work/), abgerufen am 25.12.2026.
