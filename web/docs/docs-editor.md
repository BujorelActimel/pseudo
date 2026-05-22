# Pseudo++

## Despre Proiect

Pseudo++ este un interpretor și editor pentru limbajul pseudocod, facut pentru 
elevi si profesorii de informatică din România.

Codul sursă este disponibil pe [GitHub](https://github.com/BujorelActimel/pseudo).

### Filozofie

Cred că programarea se învață făcând, nu privind. Ciclul e simplu:

1. Citești problema
2. Te gândești la o soluție
3. O scrii
4. O testezi
5. Nu merge? Repeti de la 2.

Acest proces nu se poate face cu pixul pe hârtie. Ai nevoie să vezi ce face codul tău, să experimentezi, să greșești și să încerci din nou.

### Privat și Offline

Pseudo++ funcționează **complet în browser**, fără server sau conexiune la internet după încărcarea inițială:

- **Zero analytics** — nu colectăm date
- **Zero telemetrie** — nimic nu părăsește browserul
- **Offline-ready** — odată încărcat, funcționează fără internet
- **Self-hosted** — poate fi hostat pe orice server static

### Self-Hosting

Pentru a hosta propria instanță, descarcati arhiva `pseudo-web.zip` din sectiunea `release` 
de la repoul de pe [github](https://github.com/BujorelActimel/pseudo) si porniti orice 
server HTTP static din directorul(folderul) in care ati dezarhivat arhiva.

---

## Interfața

Editorul este împărțit în două panouri principale:

- **Editor** (stânga) — Aici scrieți codul pseudocod
- **Consolă** (dreapta) — Aici apare output-ul și introduceți input-ul

Puteți redimensiona panourile trăgând de separatorul dintre ele.

### Tab-uri pentru Fișiere

Editorul suportă mai multe fișiere prin sistem de tab-uri:

| Acțiune | Cum |
|---------|-----|
| Fișier nou | Click pe butonul `+` |
| Redenumire | Dublu-click pe tab |
| Închidere | Click pe `×` din tab |

> **Tip:** Fișierele sunt salvate automat în browser (localStorage) și vor fi restaurate la următoarea vizită.

## Execuție

### Butoane de Control

| Buton | Funcție | Descriere |
|-------|---------|-----------|
| Play (verde) | **Run** | Execută programul normal |
| Bug (galben) | **Debug** | Execută pas cu pas, cu vizualizare variabile |
| Stop (roșu) | **Stop** | Oprește execuția curentă |

### Modul Debug

Modul debug execută programul o instrucțiune la un moment dat, afișând starea variabilelor după fiecare pas.

#### Pornire

Apăsați butonul **Bug** (galben). Bara de control a debugger-ului apare în toolbar, iar panoul **Variabile** apare sub consolă.

#### Butoane de control

| Buton | Scurtătură | Funcție |
|-------|------------|---------|
| Pas | `F11` | Execută o instrucțiune și avansează |
| Continuă | `F5` | Rulează până la capăt (sau până la eroare / input) |
| Oprește | `Shift+F5` | Oprește sesiunea de debug |

#### Panoul Variabile

Apare în colțul din dreapta-jos în timpul sesiunii de debug:

- **Tabel variabile** — afișează numele, tipul și valoarea fiecărei variabile
- **Variabile modificate** — rândul apare evidențiat după un pas care a schimbat valoarea
- **Contor de pași** — `Pas N` afișat în header-ul panoului
- **Afișare condiție** — deasupra tabelului apare ultima condiție evaluată (`daca`, `cat timp`, etc.) cu rezultatul ei: `TRUE` sau `FALSE`

#### Flux tipic

```
Apasă Debug → programul se oprește la prima instrucțiune
→ Apasă Pas (F11) repetat pentru a avansa linie cu linie
→ Apasă Continuă (F5) pentru a rula restul programului rapid
```

Dacă programul ajunge la o instrucțiune `citeste` în timpul debug-ului, se va cere input înainte ca execuția să continue.

## Consola

### Output

Rezultatele comenzii `scrie` apar în consolă. Fiecare apel `scrie` generează o linie nouă.

### Input

Când programul ajunge la o comandă `citeste`:

1. Apare un prompt `>` în consolă
2. Tastați valoarea dorită
3. Apăsați `Enter` pentru a trimite valoarea

> **Note:** Dacă programul pare blocat, verificați dacă așteaptă input (căutați promptul `>`).

### Curățare

Butonul `×` din header-ul consolei șterge tot conținutul afișat.

## Analiză Statică

Editorul analizează codul în timp real și semnalează problemele prin **sublinieri colorate** direct în editor:

| Culoare | Semnificație |
|---------|-------------|
| Roșu | Eroare de sintaxă — codul nu poate fi executat |
| Galben | Avertisment — cod valid dar potențial problematic |
| Albastru | Informație — observație fără impact asupra execuției |

Treceți cursorul peste o subliniere pentru a vedea mesajul complet și codul diagnosticului (ex: `[W001]`).

### Avertismente detectate

| Cod | Descriere |
|-----|-----------|
| W001 | Împărțire sau modulo la zero |
| W002 | Auto-atribuire (`x <- x`) |
| W003 | Condiție cu rezultat constant (mereu adevărată sau mereu falsă) |
| W004 | Bloc gol (`daca`, `pentru`, etc. fără nicio instrucțiune) |
| W005 | Interschimbare manuală prin variabilă temporară (recomandare: `a <-> b`) |
| W006 | Variabila de control a unui `pentru` este modificată în interiorul buclei |
| W007 | Variabilă atribuită dar niciodată citită |
| W008 | Variabilă folosită înainte de a fi atribuită |
| W009 | `citeste x` urmat imediat de `x <- ...` fără ca `x` să fie folosit |
| W010 | Variabila unui `pentru` interior coincide cu cea a unui `pentru` exterior |

## Normalizare (Format)

Butonul **Format** (iconița cu linii, în colțul dreapta-sus al editorului) normalizează simbolurile speciale din cod: înlocuiește variante Unicode cu echivalentele ASCII standard.

### Simboluri acceptate

Puteți scrie codul cu oricare dintre variantele de mai jos — butonul Format le va normaliza automat:

| Scrieți | Se normalizează la |
|---------|-------------------|
| `←` | `<-` |
| `≤` | `<=` |
| `≥` | `>=` |
| `≠` | `!=` |
| `<-->`, `<--->` | `<->` |
| `„text"`, `"text"` | `"text"` |

> **Tip:** Normalizarea nu este automată — dacă codul conține simboluri Unicode nerecunoscute, apăsați butonul Format înainte de a rula.

## Modul Vizual

Toggle-ul **Vizual** din bara de tab-uri schimbă afișarea codului pentru a arăta la fel ca în subiectele de BAC.

### Ce face?

Când este activat:

- **Ligaturi** — `<-` devine `←`, `<=` devine `≤`, etc.
- **Marcaj `sf`** — `sf` este înlocuit cu `└■`, aliniat cu ghidajele de indentare

### Exemplu

```pseudo
daca x > 0 atunci
    pentru i <- 1, 10 executa
        scrie i
    sf
sf
```

Cu modul vizual, `<-` apare ca `←` și fiecare `sf` apare ca `└■`.

> **Note:** Afectează doar afișarea. Codul salvat rămâne neschimbat.

## Transpilare

Pseudo++ poate converti codul pseudocod în **C**, **C++** sau **Pascal**.

### Cum se folosește

1. Apăsați butonul **Transpilează** din toolbar (cu labelul limbajului curent, ex: `C`)
2. Codul transpilat apare în un panou nou, în dreapta editorului
3. Apăsați **Copiază** (iconița de copiere) pentru a copia codul în clipboard
4. Apăsați **×** pentru a închide panoul

### Schimbare limbaj

Apăsați săgeata `▾` de lângă butonul Transpilează pentru a alege între **C**, **C++** și **Pascal**.

## Echivalență Bucle

Orice buclă din cod poate fi convertită automat într-o formă echivalentă.

### Cum se folosește

1. **Pictograma de buclă** `⇄` apare în marginea din stânga a editorului, pe linia cu cuvântul cheie al buclei (`pentru`, `cat timp`, `repeta`, `executa`)
2. Click pe pictogramă → apare un popup cu opțiunile de conversie
3. Alegeți tipul de buclă dorit
4. Panoul de **Echivalență** se deschide, afișând codul original și cel modificat în paralel
5. Apăsați **✓** pentru a aplica modificarea în fișierul curent, sau **↗** pentru a deschide rezultatul într-un tab nou

> **Note:** Butonul `pentru` este disponibil doar dacă bucla originală este deja de tip `pentru` — conversia în `pentru` nu este posibilă pentru bucle `cat timp` sau `repeta` (numărul de iterații nu este cunoscut).

## Scurtături de Tastatură

### Execuție

| Scurtătură | Acțiune |
|------------|---------|
| `F11` | Pas următor (debug) |
| `F5` | Continuă (debug) |
| `Shift+F5` | Oprește debug |

### Editare

| Scurtătură | Acțiune |
|------------|---------|
| `Ctrl` + `Z` | Anulează (undo) |
| `Ctrl` + `Shift` + `Z` | Refă (redo) |
| `Ctrl` + `X` | Taie selecția |
| `Ctrl` + `C` | Copiază selecția |
| `Ctrl` + `V` | Lipește |
| `Ctrl` + `A` | Selectează tot |

### Linii

| Scurtătură | Acțiune |
|------------|---------|
| `Ctrl` + `/` | Comentează/decomentează linia |
| `Alt` + `↑` | Mută linia în sus |
| `Alt` + `↓` | Mută linia în jos |
| `Ctrl` + `Shift` + `K` | Șterge linia |
| `Ctrl` + `Enter` | Inserează linie dedesubt |

### Căutare

| Scurtătură | Acțiune |
|------------|---------|
| `Ctrl` + `F` | Caută |
| `Ctrl` + `H` | Caută și înlocuiește |
| `F3` / `Enter` | Următoarea apariție |
| `Shift` + `F3` | Apariția anterioară |
| `Ctrl` + `D` | Selectează următoarea apariție a cuvântului |

### Navigare

| Scurtătură | Acțiune |
|------------|---------|
| `Ctrl` + `G` | Mergi la linia... |
| `Ctrl` + `Home` | Mergi la începutul fișierului |
| `Ctrl` + `End` | Mergi la sfârșitul fișierului |
| `Ctrl` + `←` / `→` | Sari peste cuvânt |

## Persistența Datelor

Editorul salvează automat:

- **Fișierele deschise** — conținutul și numele
- **Tab-ul activ** — care fișier era selectat
- **Dimensiunea panourilor** — proporția editor/consolă

Datele sunt stocate în `localStorage` și persistă între sesiuni. Pentru a reseta:

1. Deschideți DevTools (`F12`)
2. Tab-ul Application → Local Storage
3. Ștergeți intrarea `pseudo_editor_state`

---

## Detalii Tehnice

Pseudo++ este format din două componente principale:

1. **Interpretorul** — scris în C, compilat la WebAssembly, rulează direct în browser
2. **Editorul** — bazat pe [Monaco Editor](https://microsoft.github.io/monaco-editor/) (același editor ca în VS Code)

Totul rulează local în browser, codul tău nu este trimis nicăieri.

Pentru mai multe detalii tehnice, vezi [repository-ul GitHub](https://github.com/BujorelActimel/pseudo).
