#pragma once
void InitializeVitaPlatform(int& argc, char**& argv);
void ReportVitaMemory();
#if defined(__vita__) && defined(MH3_PGO_GENERATE)
void NotifyVitaPgoSceneReady();
#else
inline void NotifyVitaPgoSceneReady() {}
#endif
