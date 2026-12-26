# Trade Auction API

The addon publishes the character name and selected wanted item when the player confirms a request, with the offered item included for item-for-item trades. The catalog shows modifier combinations from the installed game data. Inventory and bank contents stay in the game. An installation token controls edits to its offers. Exact drop alerts run locally against a periodically refreshed index of open requests with an exact item fingerprint.

## Local verification

```sh
npm ci
npm test
npm run migrate
npm run dev
```

## Deployment

Use the existing Pages project for the published API. Bind the existing Trade Auction D1 database as DB and apply its migrations before deploying. Use a temporary deployment copy and set its database ID in `pages/wrangler.jsonc`. Configure the Pages `RATE_LIMIT_SECRET` secret. Use a separate database and secret for previews.

Deploy `pages/public` in advanced mode on the production branch. Check `GET /v1/health` at the Pages hostname in `Source/https_client.h`. The response header `X-Trade-Auction-Backend` identifies the Pages runtime. Check the offer and wanted endpoints before removing an earlier deployment.

The Pages API uses the shared routes in `worker.js`. D1 enforces identity and write limits across instances. Expired offers are excluded immediately and removed in bounded batches during normal use.
