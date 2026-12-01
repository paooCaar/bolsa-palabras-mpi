# ============================================================================
# Makefile - Bolsa de Palabras con MPI
# ----------------------------------------------------------------------------
# Este archivo es la "receta" para compilar el proyecto. En lugar de escribir
# el comando largo de compilación cada vez, basta con escribir:
#
#   make              -> compila el programa y lo deja en bin/bolsa_palabras
#   make run          -> compila (si hace falta) y corre con libros.txt
#   make run-local    -> igual, pero con los libros de la carpeta libros/
#   make clean        -> borra el ejecutable y los CSV generados
#
# Versión sin comentarios (carpeta sin_comentarios/), mismo programa:
#   make sin           -> compila y lo deja en bin/bolsa_sin
#   make run-sin       -> corre la versión sin comentarios con libros.txt
#   make run-local-sin -> corre la versión sin comentarios con libros/
#
# Para cambiar el número de procesos:  make run NP=6
# ============================================================================

# Compilador: mpic++ es g++/clang++ con las rutas de MPI ya configuradas,
# así no tenemos que indicar a mano dónde están mpi.h ni la biblioteca de MPI.
CXX      = mpic++

# -O2        : optimizaciones del compilador (el programa corre más rápido)
# -std=c++17 : versión de C++ que usamos
# -Wall      : muestra advertencias útiles al compilar
CXXFLAGS = -O2 -std=c++17 -Wall

# libcurl es la biblioteca que usamos para descargar los libros de internet.
# En macOS ya viene instalada; solo hay que indicarle al compilador que la use.
LDLIBS   = -lcurl

# Archivos del proyecto
FUENTE   = src/bolsa_palabras.cpp
CABECERA = src/utilidades.hpp
BINARIO  = bin/bolsa_palabras

# Versión sin comentarios: mismo código, solo sin comentarios.
# Usa su propio utilidades.hpp (el que está en sin_comentarios/).
FUENTE_SIN   = sin_comentarios/bolsa_palabras.cpp
CABECERA_SIN = sin_comentarios/utilidades.hpp
BINARIO_SIN  = bin/bolsa_sin

# Número de procesos por defecto para "make run" y "make run-local"
NP       = 4

# Estos nombres son acciones, no archivos; así make no los confunde con
# archivos que pudieran llamarse igual.
.PHONY: all run run-local sin run-sin run-local-sin clean

# Lo que se hace al escribir solo "make": construir el ejecutable.
all: $(BINARIO)

# Cómo construir el ejecutable. Se vuelve a compilar solo si cambió
# bolsa_palabras.cpp o utilidades.hpp (make compara las fechas de los archivos).
# "mkdir -p bin" crea la carpeta bin/ si no existe (git no guarda carpetas vacías).
$(BINARIO): $(FUENTE) $(CABECERA)
	mkdir -p bin
	$(CXX) $(CXXFLAGS) $(FUENTE) -o $(BINARIO) $(LDLIBS)

# Correr con las URLs de libros.txt (descarga desde internet).
run: $(BINARIO)
	mpirun -np $(NP) ./$(BINARIO) libros.txt

# Correr con los libros ya descargados en libros/ (no necesita internet).
run-local: $(BINARIO)
	mpirun -np $(NP) ./$(BINARIO) libros_locales.txt

# ---- Versión sin comentarios ----
# Mismas reglas que arriba, pero con los archivos de sin_comentarios/.
# Se corre desde la carpeta principal para que encuentre libros.txt y libros/.
sin: $(BINARIO_SIN)

$(BINARIO_SIN): $(FUENTE_SIN) $(CABECERA_SIN)
	mkdir -p bin
	$(CXX) $(CXXFLAGS) $(FUENTE_SIN) -o $(BINARIO_SIN) $(LDLIBS)

run-sin: $(BINARIO_SIN)
	mpirun -np $(NP) ./$(BINARIO_SIN) libros.txt

run-local-sin: $(BINARIO_SIN)
	mpirun -np $(NP) ./$(BINARIO_SIN) libros_locales.txt

# Dejar la carpeta limpia: borra lo que genera la compilación y la ejecución.
clean:
	rm -rf bin bolsa_palabras.csv bolsa_palabras_serial.csv
