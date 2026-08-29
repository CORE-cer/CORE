import { GetQueryInfoSchema } from "@/schemas/querySchema";
import { GetStreamInfoSchema } from "@/schemas/streamInfoSchema";
import { z } from "zod";

declare const __brand: unique symbol;
type Brand<B> = { [__brand]: B };
export type Branded<T, B> = T & Brand<B>;

// Editor Types
// export type EditorRef = {
//   getEditor: () => import('monaco-editor-core').editor.IStandaloneCodeEditor | null;
// };

// Query Related Types

export type QueryId = Branded<number, "QueryId">;
export type StreamId = Branded<number, "StreamId">;

type GetQueryInfoSchemaType = z.infer<typeof GetQueryInfoSchema>;
type GetStreamInfoSchemaType = z.infer<typeof GetStreamInfoSchema>;

export type QueryInfo = GetQueryInfoSchemaType & { queryId: QueryId };
export type StreamInfo = GetStreamInfoSchemaType & { streamId: StreamId };

export type QueryIdToQueryInfoMap = Map<QueryId, QueryInfo>;
export type QueryIdToQueryStatMap = Map<QueryId, QueryStats>;
export type QueryIdToQueryWebSocketMap = Map<QueryId, WebSocket>;

export type ExampleData = {
  title: string;
  short_title: string;
  query: string;
  streamType?: StreamType; // Add stream type to examples
};

// Stream Types
export type StreamType = "coinbase" | "bluesky";

export type StreamTypeExamples = Record<StreamType, ExampleData[]>;

export type StreamTypeSchemas = Record<StreamType, object>;

// Stream and Event Types
export type EventInfo = {
  id: string;
  name: string;
  attributes_info: {
    name: string;
  }[];
};

export const EventDataSchema = z.object({
  event_type_id: z.number(),
  stream_type_id: z.number(),
  attributes: z.array(z.union([z.string(), z.number(), z.boolean()])),
});

export const ComplexEventSchema = z.object({
  start: z.number(),
  end: z.number(),
  events: z.array(z.record(z.string(), EventDataSchema)),
});

export const HitSchema = ComplexEventSchema.array();

export type FormattedComplexEvent = {
  eventName: string;
  attributes: Record<string, string | number | boolean>;
};

export type FormattedMarkedComplexEvent = {
  start: Date;
  end: Date;
  complexEvents: Record<string, FormattedComplexEvent[]>;
};

export type FormattedHit = {
  end: Date;
  complexEvents: FormattedMarkedComplexEvent[];
};

export type DataItem = {
  qid: QueryId;
  data: FormattedHit;
};

// Statistics Types
export type HitCount = {
  numHits: number;
  numComplexEvents: number;
};

export type HitStats = {
  max: number;
  total: number;
};

export type PerSecStat = {
  time: Date;
} & HitCount;

export type QueryStats = {
  perSec: PerSecStat[];
  hitStats: HitStats;
  complexEventStats: HitStats;
};

// View Mode Types
export type ViewMode = "list" | "stats" | "charts" | "timeline";

// Timeline Types
export type TimelineEvent = {
  id: string;
  queryId: QueryId;
  receivedAt: Date;
  data: FormattedMarkedComplexEvent;
};

export type TimelineConfig = {
  timeHorizonSeconds: number;
  maxEventsPerQuery: number;
};

// Stream Stats Types
export type StreamStats = {
  name: string;
  events_per_sec: number;
  total_events: number;
  last_event_seconds_ago: number | null;
  status: "live" | "stale" | "inactive";
  event_types: string[];
};
