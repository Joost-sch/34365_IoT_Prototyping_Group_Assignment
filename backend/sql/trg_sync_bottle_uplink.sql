-- bottle uplink -> drink in water_logs
create or replace function public.sync_bottle_uplink_to_water()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
    v_device_id   text;
    v_weight      float4;
    v_prev_weight float4;
    v_drank       float4;
    v_time_drank  timestamptz;
begin
    begin
        -- only bottle uplinks (port 1)
        if (new.payload -> 'uplink_message' ->> 'f_port')::int is distinct from 1 then
            return new;
        end if;

        v_device_id  := new.payload -> 'end_device_ids' ->> 'device_id';
        v_weight     := (new.payload -> 'uplink_message' -> 'decoded_payload' ->> 'remaining_weight_g')::float4;
        v_time_drank := coalesce((new.payload ->> 'received_at')::timestamptz, now());

        if v_device_id is null or v_weight is null then
            return new;
        end if;

        -- last weight from the same bottle
        select (u.payload -> 'uplink_message' -> 'decoded_payload' ->> 'remaining_weight_g')::float4
          into v_prev_weight
          from public.uplinks u
         where u.id < new.id
           and u.payload -> 'end_device_ids' ->> 'device_id' = v_device_id
           and u.payload -> 'uplink_message' ->> 'f_port' = '1'
           and u.payload -> 'uplink_message' -> 'decoded_payload' ->> 'remaining_weight_g' is not null
         order by u.id desc
         limit 1;

        v_drank := v_prev_weight - v_weight;

        -- check drink > 10g
        if v_drank >= 10 then
            insert into public.water_logs (device_id, water_drank, time_drank)
            values (v_device_id, v_drank, v_time_drank);
        end if;
    -- never block the uplink insert
    exception when others then
        raise warning 'sync_bottle_uplink_to_water failed for uplinks.id %: % (%)',
            new.id, sqlerrm, sqlstate;
    end;
    return new;
end;
$$;

drop trigger if exists trg_sync_bottle_uplink on public.uplinks;
create trigger trg_sync_bottle_uplink
    after insert on public.uplinks
    for each row execute function public.sync_bottle_uplink_to_water();
