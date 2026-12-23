-- MangaDex API v5 extension for PocketManga (Lua 5.4)
local M = {
    id = "mangadex",
    name = "MangaDex",
    version = "1.0",
    lang = "multi",
    base_url = "https://api.mangadex.org"
}

local HEADERS = {
    ["Accept"] = "application/json",
    ["User-Agent"] = "PocketManga/0.1 (PocketBook PB618)"
}

local function pick_localized(tbl, pref)
    if type(tbl) ~= "table" then return "" end
    if pref and tbl[pref] and tbl[pref] ~= "" then return tbl[pref] end
    if tbl["ru"] and tbl["ru"] ~= "" then return tbl["ru"] end
    if tbl["en"] and tbl["en"] ~= "" then return tbl["en"] end
    if tbl["ja-ro"] and tbl["ja-ro"] ~= "" then return tbl["ja-ro"] end
    for _, v in pairs(tbl) do
        if type(v) == "string" and v ~= "" then return v end
    end
    return ""
end

local function extract_cover_and_author(item, manga_id)
    local cover_file = ""
    local author = ""
    if type(item.relationships) == "table" then
        for _, rel in ipairs(item.relationships) do
            if rel.type == "cover_art" and rel.attributes and rel.attributes.fileName then
                cover_file = rel.attributes.fileName
            elseif rel.type == "author" and rel.attributes and rel.attributes.name and author == "" then
                author = rel.attributes.name
            end
        end
    end
    local cover_url = ""
    if cover_file ~= "" then
        cover_url = "https://uploads.mangadex.org/covers/" .. manga_id .. "/" .. cover_file .. ".256.jpg"
    end
    return cover_url, author
end

local function parse_manga_obj(item, pref_lang)
    local attr = item.attributes or {}
    local title = pick_localized(attr.title, pref_lang)
    local desc = pick_localized(attr.description, pref_lang)
    local cover_url, author = extract_cover_and_author(item, item.id or "")
    local alt = ""
    if type(attr.altTitles) == "table" then
        for _, t in ipairs(attr.altTitles) do
            if t["ru"] and t["ru"] ~= "" then
                alt = t["ru"]
                break
            end
        end
    end
    return {
        id = item.id or "",
        title = (alt ~= "" and pref_lang == "ru") and alt or title,
        alt_title = (alt ~= "" and pref_lang == "ru") and title or alt,
        author = author,
        description = desc,
        status = attr.status or "",
        cover_url = cover_url
    }
end

function M.search(query, page, opts)
    local limit = 12
    local offset = math.max(0, ((page or 1) - 1) * limit)
    local lang = (opts and opts.lang) or "ru"
    local u = M.base_url .. "/manga?limit=" .. limit .. "&offset=" .. offset
        .. "&includes[]=cover_art&includes[]=author"
        .. "&contentRating[]=safe&contentRating[]=suggestive&contentRating[]=erotica"
    if query and query ~= "" then
        u = u .. "&title=" .. url.encode(query)
    else
        u = u .. "&order[followedCount]=desc"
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
            items[#items + 1] = parse_manga_obj(item, lang)
        end
    end
    local total = data.total or 0
    return {
        items = items,
        has_more = (offset + #items) < total
    }
end

function M.get_manga(id)
    local u = M.base_url .. "/manga/" .. url.encode(id) .. "?includes[]=cover_art&includes[]=author"
    local resp = http.get(u, HEADERS)
    if not resp.ok then
        error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
    end
    local data = json.decode(resp.body)
    if not data or not data.data then error("Invalid manga response") end
    return parse_manga_obj(data.data, "ru")
end

function M.get_chapters(manga_id, opts)
    local lang = (opts and opts.lang) or "ru"
    local chapters = {}
    local offset = 0
    local limit = 100
    local max_chapters = 500

    local lang_q = "&translatedLanguage[]=" .. url.encode(lang)
    if lang == "all" then
        lang_q = "&translatedLanguage[]=ru&translatedLanguage[]=en"
    end

    while #chapters < max_chapters do
        local u = M.base_url .. "/manga/" .. url.encode(manga_id) .. "/feed"
            .. "?limit=" .. limit .. "&offset=" .. offset
            .. lang_q
            .. "&order[chapter]=desc&includes[]=scanlation_group"
        local resp = http.get(u, HEADERS)
        if not resp.ok then
            error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
        end
        local data = json.decode(resp.body)
        if not data or type(data.data) ~= "table" or #data.data == 0 then
            break
        end
        for _, ch in ipairs(data.data) do
            local attr = ch.attributes or {}
            local group = ""
            if type(ch.relationships) == "table" then
                for _, rel in ipairs(ch.relationships) do
                    if rel.type == "scanlation_group" and rel.attributes and rel.attributes.name then
                        group = rel.attributes.name
                        break
                    end
                end
            end
            local num_str = attr.chapter or "0"
            local sort_val = tonumber(num_str) or 0
            -- Skip external-only chapters with 0 pages
            if (attr.pages or 0) > 0 or not attr.externalUrl then
                chapters[#chapters + 1] = {
                    id = ch.id or "",
                    volume = attr.volume or "",
                    number = num_str,
                    title = attr.title or "",
                    scanlator = group,
                    lang = attr.translatedLanguage or lang,
                    sort_order = sort_val
                }
            end
        end
        offset = offset + #data.data
        if offset >= (data.total or 0) then break end
    end
    return chapters
end

function M.get_pages(chapter_id, opts)
    local use_saver = true
    if opts and opts.data_saver == false then
        use_saver = false
    end
    local u = M.base_url .. "/at-home/server/" .. url.encode(chapter_id)
    local resp = http.get(u, HEADERS)
    if not resp.ok then
        error("HTTP " .. tostring(resp.status) .. " " .. tostring(resp.error))
    end
    local data = json.decode(resp.body)
    if not data or not data.baseUrl or not data.chapter then
        error("Invalid at-home response")
    end
    local ch = data.chapter
    local files = nil
    local quality = "data"
    if use_saver and type(ch.dataSaver) == "table" and #ch.dataSaver > 0 then
        files = ch.dataSaver
        quality = "data-saver"
    elseif type(ch.data) == "table" then
        files = ch.data
        quality = "data"
    end
    local pages = {}
    if files then
        local base = data.baseUrl .. "/" .. quality .. "/" .. (ch.hash or "") .. "/"
        for _, fn in ipairs(files) do
            pages[#pages + 1] = {
                url = base .. fn,
                referer = "https://mangadex.org/"
            }
        end
    end
    return pages
end

return M
