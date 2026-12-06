#include "memoryaccess.h"

#include <QFile>

bool MemoryAccess::writeMany(const QVector<WriteRequest> &writes, QString *error) {
    for (const WriteRequest &write : writes) {
        if (!this->write(write.address, write.data, error))
            return false;
    }
    return true;
}
