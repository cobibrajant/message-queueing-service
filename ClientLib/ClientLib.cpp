/**
 * @file ClientLib.cpp
 * @brief Implementacija klijentske biblioteke (zasad samo kostur).
 */

#include "ClientLib.h"

int Connect(int clientId)
{
    (void)clientId;
    return -1; // TODO: TCP konekcija ka servisu + registracija clientId
}

int SendMessage(int clientId, int priority, void* message, int messageSize)
{
    (void)clientId; (void)priority; (void)message; (void)messageSize;
    return -1; // TODO: validacija, serijalizacija zaglavlja, sendAll
}
