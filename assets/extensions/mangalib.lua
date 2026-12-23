-- MangaLib (api.cdnlibs.org) extension for PocketManga (Lua 5.4)
local M = {
    id = "mangalib",
    name = "MangaLib",
    version = "1.0",
    lang = "ru",
    base_url = "https://api.cdnlibs.org/api"
}

local HEADERS = {
    ["Accept"] = "application/json",
    ["Referer"] = "https://mangalib.me/",
    ["Site-Id"] = "1",
    ["User-Agent"] = "Mozilla/5.0 (X11; Linux x86_64) PocketManga/0.1"
}

local cached_img_server = nil

local function get_image_server()
    if cached_img_server then return cached_img_server end
    local resp = http.get(M.base_url .. "/constants?fields[]=imageServers", HEADERS)
    if resp.ok then
        local data = json.decode(resp.body)
        if data and data.data and type(data.data.imageServers) == "table" then
            local fallback = nil
            for _, srv in ipairs(data.data.imageServers) do
                local ok_site = false
                if type(srv.site_ids) == "table" then
                    for _, sid in ipairs(srv.site_ids) do
                        if sid == 1 then ok_site = true; break end
                    end
                end
                if ok_site and type(srv.url) == "string" and srv.url ~= "" then
                    if srv.id == "compress" then
                        cached_img_server = srv.url:gsub("/+$", "")
                        return cached_img_server
                    elseif srv.id == "main" and not fallback then
                        fallback = srv.url:gsub("/+$", "")
                    elseif not fallback then
                        fallback = srv.url:gsub("/+$", "")
                    end
                end
            end
            if fallback then
                cached_img_server = fallback
                return cached_img_server
            end
        end
    end
    cached_img_server = "https://img2.imglib.info"
    return cached_img_server
end

local function map_status(st)
    if type(st) ~= "table" then return "" end
    local id = st.id
    if id == 1 then return "ongoing" end
    if id == 2 then return "completed" end
    if id == 4 then return "hiatus" end
    if id == 5 then return "cancelled" end
    return st.label or ""
end

local function parse_item(item)
    local title = item.rus_name
    if not title or title == "" then title = item.name or item.eng_name or "" end
    local alt = item.eng_name or item.name or ""
    if alt == title then alt = "" end
    local cover_url = ""
    if type(item.cover) == "table" then
        cover_url = item.cover.default or item.cover.md or item.cover.thumbnail or ""
    end
    local author = ""
    if type(item.authors) == "table" and #item.authors > 0 then
        local names = {}
        for _, a in ipairs(item.authors) do
            if a.name and a.name ~= "" then names[#names + 1] = a.name end
        end
        author = table.concat(names, ", ")
    end
    return {
        id = item.slug_url or item.slug or tostring(item.id or ""),
        title = title,
        alt_title = alt,
        author = author,
        description = item.summary or "",
        status = map_status(item.status),
        cover_url = cover_url
    }
end

function M.search(query, page, opts)
    local p = page or 1
    local u = M.base_url .. "/manga?site_id[]=1&page=" .. tostring(p)
    if query and query ~= "" then
        u = u .. "&q=" .. url.encode(query)
    else
        u = u .. "&sort_by=views&sort_type=desc"
    end
    local resp = http.get(u, HEADERS)
    if not resp.ok then
        error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
    end
    local data, err = json.decode(resp.body)
    if not data then error("JSON error: " .. tostring(err)) end

    local items = {}
    if type(data.data) == "table" then
        for _, item in ipairs(data.data) do
            items[#items + 1] = parse_item(item)
        end
    end
    local has_more = false
    if type(data.links) == "table" and data.links.next and data.links.next ~= "" then
        has_more = true
    end
    return {
        items = items,
        has_more = has_more
    }
end

function M.get_manga(slug_url)
    local u = M.base_url .. "/manga/" .. url.encode(slug_url)
        .. "?fields[]=summary&fields[]=authors&fields[]=status"
    local resp = http.get(u, HEADERS)
    if not resp.ok then
        error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
    end
    local data = json.decode(resp.body)
    if not data or not data.data then error("Invalid MangaLib response") end
    return parse_item(data.data)
end

function M.get_chapters(slug_url, opts)
    local u = M.base_url .. "/manga/" .. url.encode(slug_url) .. "/chapters"
    local resp = http.get(u, HEADERS)
    if not resp.ok then
        error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
    end
    local data = json.decode(resp.body)
    if not data or type(data.data) ~= "table" then return {} end

    local chapters = {}
    for _, ch in ipairs(data.data) do
        local vol = tostring(ch.volume or "1")
        local num = tostring(ch.number or "0")
        local scanlator = ""
        if type(ch.branches) == "table" and #ch.branches > 0 then
            local br = ch.branches[1]
            if type(br.teams) == "table" and #br.teams > 0 and br.teams[1].name then
                scanlator = br.teams[1].name
            end
        end
        local ord = tonumber(ch.item_number) or tonumber(num) or 0
        chapters[#chapters + 1] = {
            id = slug_url .. "|" .. vol .. "|" .. num,
            volume = vol,
            number = num,
            title = ch.name or "",
            scanlator = scanlator,
            lang = "ru",
            sort_order = ord
        }
    end
    -- Reverse to show newest chapters first
    local rev = {}
    for i = #chapters, 1, -1 do
        rev[#rev + 1] = chapters[i]
    end
    return rev
end

function M.get_pages(chapter_id, opts)
    local slug, vol, num = chapter_id:match("^([^|]+)|([^|]+)|([^|]+)$")
    if not slug then
        error("Invalid chapter id: " .. tostring(chapter_id))
    end
    local srv = get_image_server()
    local u = M.base_url .. "/manga/" .. url.encode(slug) .. "/chapter"
        .. "?number=" .. url.encode(num) .. "&volume=" .. url.encode(vol)
    local resp = http.get(u, HEADERS)
    if not resp.ok then
        error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
    end
    local data = json.decode(resp.body)
    if not data or not data.data or type(data.data.pages) ~= "table" then
        error("Invalid chapter pages response")
    end
    local pages = {}
    for _, pg in ipairs(data.data.pages) do
        if type(pg.url) == "string" and pg.url ~= "" then
            local path = pg.url:gsub("^/+", "")
            pages[#pages + 1] = {
                url = srv .. "/" .. path,
                referer = "https://mangalib.me/",
                user_agent = HEADERS["User-Agent"]
            }
        end
    end
    return pages
end

return M
