# Bolsa de Palabras con MPI

Proyecto Clausura — Cómputo Paralelo y en la Nube

Programa en C++ que descarga **k libros** desde una lista de URLs, cuenta cuántas veces aparece cada palabra en cada libro y genera la **matriz de Bolsa de Palabras** en formato CSV. Tiene una **versión serial** y una **versión paralela con MPI** que funciona con **q procesos**, y al final imprime el **speed-up**.

## Requisitos (macOS)

```bash
xcode-select --install
brew install open-mpi
```
libcurl ya viene instalada en macOS.

## Compilar y ejecutar

```bash
make                                          # compila -> bin/bolsa_palabras
mpirun -np 4 ./bin/bolsa_palabras libros.txt  # q = 4 procesos
```

- **Entrada:** número de procesos (`-np q`) y archivo con las URLs (`libros.txt`, una por línea).
- También funciona **sin internet** con los libros incluidos en la carpeta `libros/`:
  `mpirun -np 4 ./bin/bolsa_palabras libros_locales.txt`
- **Salida:** `bolsa_palabras.csv` (versión paralela), `bolsa_palabras_serial.csv` (versión serial) y en pantalla los tiempos y el speed-up.
- Si pides más procesos que núcleos tiene tu compu, agrega `--oversubscribe`.

Ejemplo de salida:
```
Libros (k): 6   Procesos (q): 4

Calentando conexiones (no se mide)...
Tiempo serial:   0.8289 s
Tiempo paralelo: 0.4152 s
Speed-up:        2.00x

¿Ambas versiones dan la misma matriz? SI
Matriz guardada en: bolsa_palabras.csv
```

## Formato del CSV

Una fila por libro y una columna por palabra del vocabulario, que es la unión de las palabras de todos los libros, en orden alfabético. Cada celda indica cuántas veces aparece esa palabra en ese libro.

```
libro,art,be,is,not,or,question,romeo,...
texto1,0,3,1,2,2,1,0,...
texto2,1,0,0,0,0,0,3,...
```

## ¿Cómo funciona?

### Procesamiento de un libro (igual en ambas versiones)
1. **Obtener** el texto: si es URL (`http://`, `https://`, `file://`) se descarga con libcurl; si es una ruta normal (`libros/hamlet.txt`) se lee del disco.
2. **Limpiar**: si es un libro de Gutenberg, se quita la licencia que está antes de `*** START OF` y después de `*** END OF`.
3. **Contar**: una palabra es una secuencia de letras y todo se pasa a minúsculas. Se guarda en un `std::map<string,int>` con `conteo[palabra]++`.

### Versión serial
Un solo proceso procesa los k libros uno tras otro y luego arma el CSV.

### Versión paralela (MPI)
1. El proceso 0 lee el archivo de URLs y lo manda a todos con `MPI_Bcast`.
2. **Reparto cíclico:** el proceso `rank` se encarga de los libros `i` donde `i % q == rank`. Por ejemplo, con 6 libros y 4 procesos: P0 → {0, 4}, P1 → {1, 5}, P2 → {2}, P3 → {3}.
3. Cada proceso descarga y cuenta **sus** libros al mismo tiempo que los demás.
4. MPI no puede mandar un `map` directamente, así que cada proceso lo **serializa** a texto (`#libro` seguido de líneas `palabra conteo`).
5. El proceso 0 recibe primero los tamaños con `MPI_Gather` y después los datos con `MPI_Gatherv`, porque cada proceso manda una cantidad distinta de bytes.
6. El proceso 0 reconstruye los conteos, arma el vocabulario y escribe el CSV.

### ¿Por qué hay speed-up?
La parte más lenta es **descargar** los libros: el programa pasa casi todo el tiempo esperando la red. En la versión serial las descargas van una tras otra. En la paralela, q procesos descargan y cuentan al mismo tiempo, así que el tiempo total se acerca al del proceso con más trabajo.

### Medición justa
- Antes de medir se hace un **calentamiento** sin cronómetro: se descarga cada libro una vez. Así la primera conexión, que es más lenta, no perjudica a la versión que corre primero. Por eso con `-np 1` el speed-up sale ≈ 1.0x, que es lo esperado.
- Las dos versiones miden lo mismo: descarga, conteo, construcción del CSV y escritura del archivo. Se usa `MPI_Wtime()`.
- El programa compara las dos matrices y confirma que son idénticas.

## Archivos

| Archivo | Contenido |
|---|---|
| `src/utilidades.hpp` | Lectura de URLs, descarga, limpieza, conteo, CSV y serialización |
| `src/bolsa_palabras.cpp` | Versión serial, versión paralela, medición de tiempos y speed-up |
| `libros.txt` | Lista de URLs de los libros (se descargan de internet) |
| `libros_locales.txt` | Lista de los libros incluidos en `libros/` (sin internet) |
| `libros/` | 13 libros de Project Gutenberg ya descargados (corpus NLTK) |
| `Makefile` | Compilación |

## Nota sobre las fuentes de los libros

Durante el desarrollo, Project Gutenberg estuvo en mantenimiento (error 503). Por eso `libros.txt` usa copias de libros de Gutenberg del corpus NLTK alojadas en GitHub. El programa es genérico: sirve con **cualquier** URL de texto plano. Cuando Gutenberg esté disponible, basta con poner sus URLs en `libros.txt`; ya vienen comentadas en el archivo.
