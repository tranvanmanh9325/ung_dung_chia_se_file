#ifndef FILESHARE_DB_TYPES_H
#define FILESHARE_DB_TYPES_H

#ifdef USE_MOCK_DB
typedef struct pg_conn PGconn;
#else
#include <libpq-fe.h>
#endif

#endif /* FILESHARE_DB_TYPES_H */
