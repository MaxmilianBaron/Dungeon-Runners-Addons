import api from "../../worker.js";
import { limiter, maintain } from "../runtime.js";

export default {
    async fetch(request, env, ctx) {
        const path = new URL(request.url).pathname;
        if (!path.startsWith("/v1/")) return env.ASSETS.fetch(request);

        const now = Math.floor(Date.now() / 1000);
        const response = await api.fetch(request, {
            DB: env.DB,
            IDENTITY_LIMIT: limiter(env.DB, env.RATE_LIMIT_SECRET, "identity", 10, now),
            WRITE_LIMIT: limiter(env.DB, env.RATE_LIMIT_SECRET, "write", 20, now),
        });
        if (request.method === "GET" && path === "/v1/offers" && response.ok) maintain(env.DB, now, ctx);
        if (path === "/v1/health") {
            const identified = new Response(response.body, response);
            identified.headers.set("X-Trade-Auction-Backend", "pages");
            return identified;
        }
        return response;
    },
};
