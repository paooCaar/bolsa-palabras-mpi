#include <mpi.h>
#include <cstdio>
#include <iostream>
#include "utilidades.hpp"

std::string version_serial(const std::vector<std::string>& urls,
                           const std::vector<std::string>& nombres) {
    std::vector<Conteo> conteos(urls.size());
    for (size_t i = 0; i < urls.size(); ++i)
        conteos[i] = procesar_libro(urls[i], 0);
    return construir_csv(nombres, conteos);
}

std::string version_paralela(const std::vector<std::string>& urls,
                             const std::vector<std::string>& nombres,
                             int rank, int num_procesos) {
    const int k = static_cast<int>(urls.size());

    std::ostringstream mis_datos;
    for (int i = rank; i < k; i += num_procesos) {
        Conteo conteo = procesar_libro(urls[i], rank);
        serializar(mis_datos, i, conteo);
    }
    std::string enviar = mis_datos.str();
    int mi_tam = static_cast<int>(enviar.size());

    std::vector<int> tamanos(num_procesos), desplazamientos(num_procesos);
    MPI_Gather(&mi_tam, 1, MPI_INT,
               tamanos.data(), 1, MPI_INT,
               0, MPI_COMM_WORLD);

    std::string recibido;
    if (rank == 0) {
        int total = 0;
        for (int p = 0; p < num_procesos; ++p) {
            desplazamientos[p] = total;
            total += tamanos[p];
        }
        recibido.resize(total);
    }
    MPI_Gatherv(enviar.data(), mi_tam, MPI_CHAR,
                rank == 0 ? &recibido[0] : nullptr,
                tamanos.data(), desplazamientos.data(),
                MPI_CHAR, 0, MPI_COMM_WORLD);

    if (rank != 0) return "";
    std::vector<Conteo> conteos(k);
    deserializar(recibido, conteos);
    return construir_csv(nombres, conteos);
}

std::vector<std::string> repartir_urls(std::vector<std::string> urls, int rank) {
    std::string juntas;
    if (rank == 0)
        for (const auto& u : urls) juntas += u + '\n';

    int tam = static_cast<int>(juntas.size());
    MPI_Bcast(&tam, 1, MPI_INT, 0, MPI_COMM_WORLD);
    juntas.resize(tam);
    MPI_Bcast(&juntas[0], tam, MPI_CHAR, 0, MPI_COMM_WORLD);

    if (rank != 0) {
        urls.clear();
        std::istringstream in(juntas);
        std::string u;
        while (std::getline(in, u)) if (!u.empty()) urls.push_back(u);
    }
    return urls;
}

int main(int argc, char* argv[]) {
    MPI_Init(&argc, &argv);
    curl_global_init(CURL_GLOBAL_DEFAULT);

    int rank, num_procesos;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &num_procesos);

    std::string archivo_urls = argc > 1 ? argv[1] : "libros.txt";
    std::string salida_csv   = argc > 2 ? argv[2] : "bolsa_palabras.csv";

    std::vector<std::string> urls;
    int ok = 1;
    if (rank == 0) {
        try { urls = leer_urls(archivo_urls); }
        catch (const std::exception& e) { std::cerr << "ERROR: " << e.what() << "\n"; ok = 0; }
        if (ok && urls.empty()) { std::cerr << "ERROR: el archivo no tiene URLs\n"; ok = 0; }
    }
    MPI_Bcast(&ok, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (!ok) { curl_global_cleanup(); MPI_Finalize(); return 1; }

    urls = repartir_urls(urls, rank);
    std::vector<std::string> nombres;
    for (const auto& u : urls) nombres.push_back(nombre_libro(u));

    if (rank == 0)
        std::printf("Libros (k): %zu   Procesos (q): %d\n\n", urls.size(), num_procesos);

    if (rank == 0) {
        std::printf("Calentando (no se mide)...\n");
        for (const auto& u : urls) procesar_libro(u, 0);
    }

    double tiempo_serial = 0.0;
    std::string csv_serial;
    MPI_Barrier(MPI_COMM_WORLD);
    if (rank == 0) {
        double inicio = MPI_Wtime();
        csv_serial = version_serial(urls, nombres);
        guardar_archivo("bolsa_palabras_serial.csv", csv_serial);
        tiempo_serial = MPI_Wtime() - inicio;
        std::printf("Tiempo serial:   %.4f s\n", tiempo_serial);
    }

    MPI_Barrier(MPI_COMM_WORLD);
    double inicio = MPI_Wtime();
    std::string csv_paralelo = version_paralela(urls, nombres, rank, num_procesos);

    if (rank == 0) {
        guardar_archivo(salida_csv, csv_paralelo);
        double tiempo_paralelo = MPI_Wtime() - inicio;

        std::printf("Tiempo paralelo: %.4f s\n", tiempo_paralelo);
        std::printf("Speed-up:        %.2fx\n\n", tiempo_serial / tiempo_paralelo);
        std::printf("¿Ambas versiones dan la misma matriz? %s\n",
                    csv_serial == csv_paralelo ? "SI" : "NO");
        std::printf("Matriz guardada en: %s\n", salida_csv.c_str());
    }

    curl_global_cleanup();
    MPI_Finalize();
    return 0;
}
