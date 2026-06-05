// Minimal ActiveMQ-CPP (CMS) publisher that connects over OpenWire and
// publishes a message whose body contains "garbage" bytes that are not valid
// UTF-8. This mirrors the deployed C++ publisher.
//
// MSG_TYPE=bytes  -> ActiveMQBytesMessage  (raw bytes are bridged verbatim to
//                    the STOMP consumer, so the invalid UTF-8 reaches stomp.py)
// MSG_TYPE=text   -> ActiveMQTextMessage   (bytes are round-tripped through
//                    modified-UTF-8 marshalling, so they usually arrive as
//                    valid UTF-8 and do NOT crash the consumer -- useful as a
//                    control case)

#include <activemq/library/ActiveMQCPP.h>
#include <activemq/core/ActiveMQConnectionFactory.h>
#include <cms/Connection.h>
#include <cms/Session.h>
#include <cms/Destination.h>
#include <cms/MessageProducer.h>
#include <cms/TextMessage.h>
#include <cms/BytesMessage.h>
#include <cms/DeliveryMode.h>

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include <unistd.h>

using namespace activemq::core;
using namespace cms;

static std::string env(const char* name, const char* dflt) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string(dflt);
}

int main() {
    const std::string brokerURI = env("BROKER_URI", "tcp://broker:61616");
    const std::string destName  = env("DEST", "test.topic");
    const std::string msgType   = env("MSG_TYPE", "bytes");
    const int period            = std::atoi(env("PERIOD_SECONDS", "3").c_str());
    const int startupDelay      = std::atoi(env("STARTUP_DELAY", "12").c_str());

    std::cout << "[publisher] starting; broker=" << brokerURI
              << " dest=" << destName << " type=" << msgType << std::endl;

    // Give the broker time to accept OpenWire connections.
    if (startupDelay > 0) sleep(startupDelay);

    // The "garbage" payload: deliberately NOT valid UTF-8.
    //   0xC3 0x28  -> a bad 2-byte sequence: 0xC3 starts a 2-byte sequence but
    //                 0x28 ('(') is not a valid continuation byte (0x80-0xBF).
    std::string badText = "prefix-";
    badText.push_back((char)0xC3);
    badText.push_back((char)0x28);
    badText += "-suffix";

    // Optional runtime override: set PAYLOAD_HEX to a hex string (any
    // non-hex chars such as spaces, commas or "0x" are ignored) to replace the
    // body with your app's real bytes -- including embedded nulls -- without
    // rebuilding. e.g. PAYLOAD_HEX="70 72 65 66 C3 28 00 78".
    const char* payloadHex = std::getenv("PAYLOAD_HEX");
    if (payloadHex && payloadHex[0] != '\0') {
        std::string hex;
        for (const char* p = payloadHex; *p; ++p) {
            if (std::isxdigit((unsigned char)*p)) hex.push_back(*p);
        }
        std::string decoded;
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
            int hi = std::isdigit((unsigned char)hex[i]) ? hex[i]-'0'
                     : std::tolower(hex[i])-'a'+10;
            int lo = std::isdigit((unsigned char)hex[i+1]) ? hex[i+1]-'0'
                     : std::tolower(hex[i+1])-'a'+10;
            decoded.push_back((char)((hi << 4) | lo));
        }
        badText = decoded;
        std::cout << "[publisher] using PAYLOAD_HEX override (" << badText.size()
                  << " bytes)" << std::endl;
    }

    const unsigned char* garbage =
        reinterpret_cast<const unsigned char*>(badText.data());
    const std::size_t garbageLen = badText.size();

    activemq::library::ActiveMQCPP::initializeLibrary();
    int rc = 0;
    try {
        ActiveMQConnectionFactory factory(brokerURI);

        // retry connecting until the broker is reachable
        Connection* connection = NULL;
        for (int attempt = 1; ; ++attempt) {
            try {
                connection = factory.createConnection();
                connection->start();
                break;
            } catch (CMSException& e) {
                std::cout << "[publisher] connect attempt " << attempt
                          << " failed: " << e.getMessage()
                          << "; retrying in 2s" << std::endl;
                if (connection) { delete connection; connection = NULL; }
                sleep(2);
            }
        }

        Session* session = connection->createSession(Session::AUTO_ACKNOWLEDGE);
        Destination* destination = session->createTopic(destName);
        MessageProducer* producer = session->createProducer(destination);
        producer->setDeliveryMode(DeliveryMode::NON_PERSISTENT);

        std::cout << "[publisher] connected; publishing every " << period
                  << "s" << std::endl;

        long seq = 0;
        while (true) {
            ++seq;
            if (msgType == "text") {
                TextMessage* msg = session->createTextMessage(badText);
                producer->send(msg);
                delete msg;
            } else {
                BytesMessage* msg = session->createBytesMessage();
                msg->writeBytes(garbage, 0, static_cast<int>(garbageLen));
                producer->send(msg);
                delete msg;
            }
            std::cout << "[publisher] sent " << msgType << " message #" << seq
                      << " (" << garbageLen << " bytes of invalid UTF-8)"
                      << std::endl;
            sleep(period);
        }
    } catch (CMSException& e) {
        std::cerr << "[publisher] CMSException: " << e.getMessage() << std::endl;
        rc = 1;
    }

    activemq::library::ActiveMQCPP::shutdownLibrary();
    return rc;
}
