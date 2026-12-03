#pragma once

#include <libpq-fe.h>

#include <memory>

namespace foreshock {

struct PgConnDelete {
    void operator()(PGconn* c) const { PQfinish(c); }
};

struct PgResultDelete {
    void operator()(PGresult* r) const { PQclear(r); }
};

using PgConn = std::unique_ptr<PGconn, PgConnDelete>;
using PgResult = std::unique_ptr<PGresult, PgResultDelete>;

}
