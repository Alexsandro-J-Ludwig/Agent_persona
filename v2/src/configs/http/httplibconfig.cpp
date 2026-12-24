#include "httplibconfig.h"
#include "src/configs/generalconfig.h"
#include "src/configs/dotenv/dotenv.h"

#include <iostream>
#include <string>

namespace Config
{
    namespace
    {
        struct Credentials
        {
            std::string id;
            std::string secret;
            bool valid() const { return !id.empty() && !secret.empty(); }
        };

        Credentials loadCredentials()
        {
            try
            {
                DotEnv::load();
            }
            catch (const std::exception &)
            {
                // return {}; // Descontinuado: as credenciais também podem vir do ambiente sem arquivo .env.
            }

            return {DotEnv::get("CF-Access-Client-Id"),
                    DotEnv::get("CF-Access-Client-Secret")};
        }

        void applyTimeouts(httplib::Client &c, const HttpProperties &p)
        {
            c.set_connection_timeout(p.connection_timeout);
            c.set_read_timeout(p.read_timeout);
            c.set_write_timeout(p.write_timeout);
        }

        void applyHeaders(httplib::Client &client, Service service, const Credentials &creds = {})
        {
            httplib::Headers headers;
            if (creds.valid())
            {
                headers.emplace("CF-Access-Client-Id", creds.id);
                headers.emplace("CF-Access-Client-Secret", creds.secret);
            }
            if (service == Service::Llama || service == Service::CPU)
            {
                // const auto apiKey = DotEnv::get("VLLM_API_KEY"); // Nome anterior do serviço vLLM.
                auto apiKey = DotEnv::get("LLAMA_API_KEY");
                if (apiKey.empty())
                    apiKey = DotEnv::get("VLLM_API_KEY"); // Compatibilidade com configurações existentes.
                if (!apiKey.empty())
                    headers.emplace("Authorization", "Bearer " + apiKey);
            }
            client.set_default_headers(headers);
        }
    }

    bool hasRemoteCredentials()
    {
        return loadCredentials().valid();
    }

    std::unique_ptr<httplib::Client> createLocalHttpClient(
        const HttpProperties &properties, Service service)
    {
        const std::string host(getLocalHost(service));
        // Carrega a chave também quando o cliente local é criado diretamente.
        try
        {
            DotEnv::load();
        }
        catch (const std::exception &)
        {
        }
        auto client = std::make_unique<httplib::Client>(host);
        applyTimeouts(*client, properties);
        applyHeaders(*client, service);
        std::cout << "[HTTP] Local: " << host << '\n';
        return client;
    }

    std::unique_ptr<httplib::Client> createHttpClient(
        const HttpProperties &properties, Service service)
    {
        const auto creds = loadCredentials();

        if (!creds.valid())
        {
            std::cerr << "Credenciais Cloudflare nao encontradas. Usando local.\n";
            return createLocalHttpClient(properties, service);
        }

        const std::string host(getRemoteHost(service));
        auto client = std::make_unique<httplib::Client>(host);

        applyTimeouts(*client, properties);
        // client->set_default_headers(...Cloudflare...); // Substituído para incluir o Bearer sem perder os cabeçalhos Cloudflare.
        applyHeaders(*client, service, creds);

        std::cout << "[HTTP] Remoto: " << host << '\n';
        return client;
    }
}
