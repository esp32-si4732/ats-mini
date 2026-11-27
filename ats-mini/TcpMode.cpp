#include "Common.h"
#include "Remote.h"
#include "TcpMode.h"

#include <WiFi.h>

static WiFiServer tcpServer(TCP_CONTROL_PORT, 1);
static WiFiClient tcpClient;
static RemoteState remoteTCPState;
static uint32_t lastListenAttempt;
static bool tcpInputResetPending = true;
static FmDxAuth tcpAuth;

static void tcpDisconnect()
{
  tcpClient.stop();
  tcpAuth.reset();
  tcpInputResetPending = true;
  remoteTCPState = RemoteState{};
}

static bool tcpIsConnected()
{
  if(!tcpClient.connected())
  {
    tcpDisconnect();
    return false;
  }
  return true;
}

static RemoteProtocol selectedProtocol(uint8_t mode)
{
  return mode == TCP_KENWOOD ? RemoteProtocol::Kenwood :
         mode == TCP_FMDX ? RemoteProtocol::FmDx : RemoteProtocol::Adhoc;
}

static InputEvent tcpReadInput(uint8_t& byte)
{
  if(tcpInputResetPending)
  {
    tcpInputResetPending = false;
    return InputEvent::SessionReset;
  }
  if(tcpClient.fd() < 0) return InputEvent::NoData;

  // Drain received bytes before checking EOF, without probing the socket for
  // every byte of a command.
  int value = tcpClient.read();
  if(value < 0)
    return tcpIsConnected() ? InputEvent::NoData : InputEvent::SessionReset;
  byte = uint8_t(value);
  return InputEvent::Byte;
}

void tcpStop()
{
  tcpDisconnect();
  tcpServer.end();
}

static void tcpPollAuth()
{
  if(tcpInputResetPending)
  {
    tcpInputResetPending = false;
    remoteTCPState = RemoteState{};
    return;
  }
  if(!tcpAuth.poll(tcpClient, remoteTCPState.input))
    tcpDisconnect();
  else
    tcpIsConnected();
}

static bool tcpSelectMode(uint8_t tcpMode)
{
  static uint8_t previousMode = TCP_OFF;
  if(tcpMode != previousMode)
  {
    // Reconnect after switching protocols; queued input belongs to the old one.
    tcpStop();
    previousMode = tcpMode;
  }
  return tcpMode == TCP_ADHOC || tcpMode == TCP_KENWOOD || tcpMode == TCP_FMDX;
}

bool tcpLoop(uint8_t tcpMode)
{
  bool networkUp = WiFi.status() == WL_CONNECTED || (WiFi.getMode() & WIFI_AP);
  if(!tcpSelectMode(tcpMode) || !networkUp)
  {
    if(tcpServer) tcpStop();
    return false;
  }

  if(!tcpServer)
  {
    if(millis() - lastListenAttempt < 1000) return false;
    lastListenAttempt = millis();
    tcpServer.begin();
    if(!tcpServer)
    {
      tcpServer.end();
      return false;
    }
    tcpServer.setNoDelay(false);
  }

  WiFiClient incoming = tcpServer.accept();
  if(incoming)
  {
    if(tcpIsConnected())
      incoming.stop(); // One controller at a time.
    else
    {
      tcpClient = incoming;
      tcpInputResetPending = true;
      if(tcpMode == TCP_FMDX && !tcpAuth.begin(tcpClient)) tcpDisconnect();
    }
  }

  if(tcpAuth.pending())
  {
    tcpPollAuth();
    return false;
  }

  return remoteLoop(tcpClient, remoteTCPState, tcpReadInput,
                    selectedProtocol(tcpMode));
}

bool tcpConsumeAbortPending(uint8_t tcpMode)
{
  if(!tcpSelectMode(tcpMode)) return false;
  if(tcpAuth.pending())
  {
    tcpPollAuth();
    return false;
  }
  return remoteConsumeAbortPending(remoteTCPState, tcpReadInput,
                                   selectedProtocol(tcpMode));
}

void tcpPublishRds(const uint8_t* group)
{
  if(!tcpAuth.pending() && !tcpInputResetPending && tcpClient.connected())
    remoteRds(tcpClient, remoteTCPState, selectedProtocol(tcpModeIdx), group);
}
