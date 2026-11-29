import { describe, expect, it } from "vitest";

import type { QueryInfo, StreamInfo } from "@/types";
import { formatHit } from "@/utils/formatHit";

describe("formatHit", () => {
  it("uses event type metadata for aliases while keeping explicit projections", () => {
    const queryInfo: QueryInfo = {
      query_id: 1,
      result_handler_identifier: 1,
      result_handler_type: 1,
      query_string: "",
      query_name: "",
      active: true,
      attribute_projection_stream_event: [],
      attribute_projection_variable: { Projected: ["selected"] },
      queryId: 1 as QueryInfo["queryId"],
    };
    const streamsInfo: StreamInfo[] = [
      {
        id: 1,
        name: "posts",
        events_info: [
          {
            id: 42,
            name: "CreatePost",
            attributes_info: [
              { name: "id", value_type: 1 },
              { name: "body", value_type: 1 },
            ],
          },
        ],
        streamId: 1 as StreamInfo["streamId"],
      },
    ];

    const formatted = formatHit(
      [
        {
          start: 1_000_000,
          end: 2_000_000,
          events: [
            {
              X: {
                event_type_id: 42,
                stream_type_id: 1,
                attributes: [7, "aliased post"],
              },
              Projected: {
                event_type_id: 42,
                stream_type_id: 1,
                attributes: [8],
              },
            },
          ],
        },
      ],
      queryInfo,
      streamsInfo,
    );

    expect(formatted.complexEvents[0]?.complexEvents).toEqual({
      X: [
        {
          eventName: "42",
          attributes: { id: 7, body: "aliased post" },
        },
      ],
      Projected: [
        {
          eventName: "42",
          attributes: { selected: 8 },
        },
      ],
    });
  });
});
